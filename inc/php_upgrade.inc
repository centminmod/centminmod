########################################################################
autodetectextensions() {

# on minor PHP version updates, auto detect is skipped for these
# extensions recompilation to speed up php recompiles. However, if php
# extension fails to compile, there is currently no menu option to
# recompile mssql, mongodb and mailparse php extensions unless you
# switch PHP major versions i.e. go from PHP 5.6 to 7.0 or 7.0 to 7.1
# or 7.0 to 5.6. This quick workaround sets AUTODETECPHP_OVERRIDE='y'
# when PHPMYYSQL='y' or # PHPMONGODB='y' or PHPMAILPARSE='y' is set
# to enable these php extensions and php extension is detected as not
# loaded into php. So that even on mionor PHP version updates the
# extensions are recompiled.
if [[ "$PHPMSSQL" = [yY] && "$(php --ri mssql | grep -o 'not present')" = 'not present' ]] || [[ "$PHPMONGODB" = [yY] && "$(php --ri mongodb | grep -o 'not present')" = 'not present' ]] || [[ "$PHPMAILPARSE" = [yY] && "$(php --ri mailparse | grep -o 'not present')" = 'not present' ]]; then
    AUTODETECPHP_OVERRIDE='y'
fi

if [[ -f "${CONFIGSCANDIR}/mssql.ini" && "$PHPMSSQL" = [yY] ]]; then
    DETECTMSSQL=y
elif [[ ! -f "${CONFIGSCANDIR}/mssql.ini" && "$PHPMSSQL" = [yY] ]]; then
    DETECTMSSQL=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTMSSQL=y
fi

if [ -f "${CONFIGSCANDIR}/xcache.ini" ]; then
    DETECTXCACHE=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTXCACHE=y
fi

if [ -f "${CONFIGSCANDIR}/apc.ini" ]; then
    DETECTAPC=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTAPC=y
fi

if [ -f "${CONFIGSCANDIR}/igbinary.ini" ]; then
    if [[ "$PHPMUVER" != 'NGDEBUG' ]]; then
        DETECTIGBINARY=y
    else
        # remove igbinary.ini when PHP NGDEBUG detected on upgrade
        DETECTIGBINARY=n
        echo "rm -rf ${CONFIGSCANDIR}/igbinary.ini"
        rm -rf "${CONFIGSCANDIR}/igbinary.ini"
    fi
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTIGBINARY=y
fi

if [[ -f "${CONFIGSCANDIR}/memcache.ini" || -f "${CONFIGSCANDIR}/memcached.ini" ]]; then
    if [[ "$PHPMUVER" != 'NGDEBUG' ]]; then
        DETECTMEMCACHED=y
    else
        # remove memcache.ini & memcached.ini when PHP NGDEBUG detected on upgrade
        DETECTMEMCACHED=n
        echo "rm -rf ${CONFIGSCANDIR}/memcache.ini"
        # echo "rm -rf ${CONFIGSCANDIR}/memcached.ini"
        rm -rf "${CONFIGSCANDIR}/memcache.ini"
        # rm -rf "${CONFIGSCANDIR}/memcached.ini"
    fi
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTMEMCACHED=y
fi

if [[ -f "${CONFIGSCANDIR}/redis.ini" || "$PHPREDIS" = [yY] ]]; then
    DETECTREDIS=y
elif [[ ! -f "${CONFIGSCANDIR}/redis.ini" && "$PHPREDIS" = [yY] ]]; then
    DETECTREDIS=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTREDIS=y
fi

if [[ -f "${CONFIGSCANDIR}/mongodb.ini" || "$PHPMONGODB" = [yY] ]]; then
    DETECTMONGODB=y
elif [[ ! -f "${CONFIGSCANDIR}/mongodb.ini" && "$PHPMONGODB" = [yY] ]]; then
    DETECTMONGODB=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTMONGODB=y
fi

if [[ -f "${CONFIGSCANDIR}/swoole.ini" || "$PHPSWOOLE" = [yY] ]]; then
    DETECTSWOOLE=y
elif [[ ! -f "${CONFIGSCANDIR}/swoole.ini" && "$PHPSWOOLE" = [yY] ]]; then
    DETECTSWOOLE=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTSWOOLE=y
fi

if [[ -f "${CONFIGSCANDIR}/zopfli.ini" || "$PHPZOPFLI" = [yY] ]]; then
    DETECTZOPFLI=y
elif [[ ! -f "${CONFIGSCANDIR}/zopfli.ini" && "$PHPZOPFLI" = [yY] ]]; then
    DETECTZOPFLI=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTZOPFLI=y
fi

if [[ -f "${CONFIGSCANDIR}/brotli.ini" || "$PHP_BROTLI" = [yY] ]]; then
    DETECTBROTLI=y
elif [[ ! -f "${CONFIGSCANDIR}/brotli.ini" && "$PHP_BROTLI" = [yY] ]]; then
    DETECTBROTLI=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTBROTLI=y
fi

if [[ -f "${CONFIGSCANDIR}/lz4.ini" || "$PHP_LZFOUR" = [yY] ]]; then
    DETECTLZFOUR=y
elif [[ ! -f "${CONFIGSCANDIR}/lz4.ini" && "$PHP_LZFOUR" = [yY] ]]; then
    DETECTLZFOUR=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTLZFOUR=y
fi

if [[ -f "${CONFIGSCANDIR}/lzf.ini" || "$PHP_LZF" = [yY] ]]; then
    DETECTLZF=y
elif [[ ! -f "${CONFIGSCANDIR}/lzf.ini" && "$PHP_LZF" = [yY] ]]; then
    DETECTLZF=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTLZF=y
fi

if [[ -f "${CONFIGSCANDIR}/zstd.ini" || "$PHP_ZSTD" = [yY] ]]; then
    DETECTZSTD=y
elif [[ ! -f "${CONFIGSCANDIR}/zstd.ini" && "$PHP_ZSTD" = [yY] ]]; then
    DETECTZSTD=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTZSTD=y
fi

if [ -f "${CONFIGSCANDIR}/zendopcache.ini" ]; then
    DETECTOPCACHE=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTOPCACHE=y
fi

if [ -f "${CONFIGSCANDIR}/mailparse.ini" ]; then
    DETECTMAILPARSE=y
    if [[ "$PHPMAILPARSE" != [yY] ]]; then
        echo "rm -rf ${CONFIGSCANDIR}/mailparse.ini"
        rm -rf "${CONFIGSCANDIR}/mailparse.ini"        
    fi
elif [[ ! -f "${CONFIGSCANDIR}/mailparse.ini" && "$PHPMAILPARSE" = [yY] ]]; then
    DETECTMAILPARSE=y
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTMAILPARSE=y
fi

# PHPIMAP=y: PHP 8.4+ builds imap from PECL (phpimap_pecl_install), which takes out its
# own imap.ini on PHP 8.3 and older (they build imap in). PHPIMAP=n takes out the imap.ini
# phpimap_pecl_install wrote; a hand-made one (no marker line) is left alone
if [[ "$PHPIMAP" = [yY] ]]; then
    DETECTIMAP=y
else
    DETECTIMAP=n
    if phpimap_ini_ours; then
        echo "rm -f ${CONFIGSCANDIR}/imap.ini"
        rm -f "${CONFIGSCANDIR}/imap.ini"
    fi
fi

if [ -f "${CONFIGSCANDIR}/imagick.ini" ]; then
    if [[ "$PHPMUVER" != 'NGDEBUG' ]]; then
        DETECTIMAGICK=y
    else
        # remove imagick.ini when PHP NGDEBUG detected on upgrade
        DETECTIMAGICK=n
        echo "rm -rf ${CONFIGSCANDIR}/imagick.ini"
        rm -rf "${CONFIGSCANDIR}/imagick.ini"
    fi
    if [[ "$PHPIMAGICK" != [yY] ]]; then
        echo "rm -rf ${CONFIGSCANDIR}/imagick.ini"
        rm -rf "${CONFIGSCANDIR}/imagick.ini"      
    fi
elif [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
    DETECTIMAGICK=y
fi

if [ -f "${CONFIGSCANDIR}/geoip.ini" ]; then
    DETECTGEOIP=y
else
    DETECTGEOIP=y
fi

}

########################################################################
# PHP extension directory, or empty output and status 1 when PHP is not installed.
# Ask php-config rather than parsing its extension_dir= line, which PHP 8.4+
# writes with double quotes instead of single quotes.
php_extension_dir() {
  local dir
  dir=$(/usr/local/bin/php-config --extension-dir 2>/dev/null)
  [[ "$dir" = /* ]] || return 1
  printf '%s\n' "$dir"
}

########################################################################
# Point ini files at the installed PHP's extension directory. Runs right after
# make install, before any extension build can fail, and replaces every stale
# sibling (no-)debug-(non-)zts-YYYYMMDD dir rather than one remembered old dir,
# so a rerun after a failed upgrade still repairs what the earlier run left.
php_ini_extdir_rewrite() {
  local newdir base_re new_rep stale ini
  newdir=$(php_extension_dir) || return 0
  [[ "${newdir##*/}" =~ ^(no-)?debug-(non-)?zts-[0-9]{8}$ ]] || return 0
  base_re=$(printf '%s' "${newdir%/*}" | sed 's/[][\.*^$+?(){}|#]/\\&/g')
  new_rep=$(printf '%s' "$newdir" | sed 's/[&#\]/\\&/g')
  stale="${base_re}/(no-)?debug-(non-)?zts-[0-9]{8}"
  for ini in "${CONFIGSCANDIR}"/*.ini; do
    [[ -f "$ini" ]] || continue
    grep -oE "$stale" "$ini" | grep -qvxF "$newdir" || continue
    echo "updating PHP extension dir in $ini"
    sed -i -E "s#${stale}#${new_rep}#g" "$ini" || return 1
  done
}

########################################################################
php_ext_so_missing() {
  # $1 = .so basename (without .so). Returns 0 (true) ONLY when the extension
  # dir is KNOWN and the .so is genuinely absent. An unknown dir must NEVER be
  # reported as "missing" - a box with no PHP would otherwise trigger a build storm.
  # Derives the dir itself rather than using PHPEXTDIR_AUTODETECT (:176), which is
  # assigned only inside autodetectinstallextensions() and is empty on this path.
  local ext="$1" extdir
  extdir=$(php_extension_dir) || return 1
  [ -d "$extdir" ] || return 1
  [ -f "${CONFIGSCANDIR}/${ext}.ini" ] || return 1
  [ -f "${extdir}/${ext}.so" ] && return 1
  return 0
}

########################################################################
# Last step of menu 5, after every extension build: disable any ini whose
# extension= or zend_extension= file is missing, so PHP never logs "Unable to
# load dynamic library" for an extension that could not be built for this PHP
# (swoole or memcache on PHP 8.6, ionCube without a loader). Runs on major
# upgrades too, where the orphan repair above is skipped. The ini is renamed to
# .ini.missing-so so its settings are kept, and php_ext_missing_so_ini_restore
# puts it back at the start of the next menu 5 run so the build is retried.
# OPcache is skipped: PHP 8.5+ builds it in and has no opcache.so.
php_ext_orphan_ini_disable() {
  local extdir ini so path missing
  extdir=$(php_extension_dir) || return 0
  [ -d "$extdir" ] || return 0
  for ini in "${CONFIGSCANDIR}"/*.ini; do
    [ -f "$ini" ] || continue
    missing=''
    # the whole value without its ; comment or quotes: PHP joins extension="<dir>"/memcached.so,
    # the form older memcached.ini writers made from PHP 8.4+ php-config, into one path
    while IFS= read -r so || [ -n "$so" ]; do
      [ -n "$so" ] || continue
      case "${so##*/}" in opcache|opcache.so) continue ;; esac
      if [[ "$so" = /* ]]; then
        path="$so"
      else
        path="${extdir}/${so}"
        [[ "$path" = *.so ]] || path="${path}.so"
      fi
      [ -f "$path" ] || missing="${missing} ${so}"
    done < <(sed -nE "/^[[:space:]]*(zend_)?extension[[:space:]]*=/{s/^[^=]*=//; s/;.*//; s/[\"']//g; s/^[[:space:]]+//; s/[[:space:]]+\$//; p;}" "$ini")
    if [ -n "$missing" ]; then
      cecho "disabling ${ini} (missing:${missing}), renamed to ${ini##*/}.missing-so" $boldyellow
      mv -f "$ini" "${ini}.missing-so"
    fi
  done
}

# Start of menu 5: restore inis the last run's php_ext_orphan_ini_disable set
# aside, so extension detection sees them again and retries their builds
php_ext_missing_so_ini_restore() {
  local ini
  for ini in "${CONFIGSCANDIR}"/*.ini.missing-so; do
    [ -f "$ini" ] || continue
    [ -e "${ini%.missing-so}" ] && continue
    echo "restoring ${ini%.missing-so} to retry its build"
    mv -f "$ini" "${ini%.missing-so}"
  done
}

########################################################################
# PHP 8.6 upgrade notes for menu 5, shown only when moving from PHP < 8.6 to
# 8.6+. 'pre' runs before the build, while the old PHP still answers php -m,
# and records what will be lost; 'post' repeats the notes at the end so they
# are not lost in the build output.
php86_upgrade_notice() {
  local ext loaded
  if [[ "$1" = 'pre' ]]; then
    PHP86_NOTICE='n'
    PHP86_NOTICE_EXTS=''
    [[ "$PHPMUVER" =~ ^([0-9]+)\.([0-9]+)$ ]] || return 0
    (( BASH_REMATCH[1] * 100 + BASH_REMATCH[2] >= 806 )) || return 0
    [[ "$(/usr/local/bin/php-config --vernum 2>/dev/null)" =~ ^[0-9]+$ ]] || return 0
    [[ "$(/usr/local/bin/php-config --vernum)" -lt 80600 ]] || return 0
    PHP86_NOTICE='y'
    loaded=$(php -m 2>/dev/null)
    for ext in memcache mcrypt swoole imap pspell 'ionCube Loader'; do
      # PHPIMAP=y builds imap from PECL for PHP 8.4+ (phpimap_pecl_install), but not for a thread-safe PHP
      [[ "$ext" = imap && "$PHPIMAP" = [yY] ]] &&
        ! grep -qE -- '(^|[[:space:]])--enable-zts(=yes)?([[:space:]]|$)' <<< "${PHP_EXTRAOPTS:-}" && continue
      grep -qixF "$ext" <<< "$loaded" && PHP86_NOTICE_EXTS="${PHP86_NOTICE_EXTS:+${PHP86_NOTICE_EXTS}, }${ext}"
    done
  fi
  [[ "$PHP86_NOTICE" = 'y' ]] || return 0
  echo
  cecho "-------------------------------------------------------------------" $boldyellow
  cecho "PHP 8.6 upgrade notes" $boldyellow
  if [[ -n "$PHP86_NOTICE_EXTS" ]]; then
    cecho "* Not available on PHP 8.6, so not loaded after this upgrade: ${PHP86_NOTICE_EXTS}" $boldyellow
    cecho "  memcache, mcrypt, swoole and ionCube have no PHP 8.6 release yet;" $boldyellow
    cecho "  imap and pspell left PHP core in PHP 8.4 (PHPIMAP='y' builds imap from PECL)" $boldyellow
  fi
  cecho "* PHP 8.6 php.ini defaults: session.use_strict_mode=1, session.cookie_httponly=1" $boldyellow
  cecho "  and session.cookie_samesite=Lax. Apps that need sessions on cross-site POST" $boldyellow
  cecho "  returns (payment gateways, SSO) may need overrides in a separate file such as" $boldyellow
  cecho "  ${CONFIGSCANDIR}/zz-session.ini, which menu 5 does not overwrite" $boldyellow
  if [[ "$PHPMONGODB" = [yY] ]]; then
    cecho "* mongodb PHP extension moves to ${MONGODBPHP_EIGHTSIX_VER} on PHP 8.6 (2.x API)" $boldyellow
  fi
  if [[ "$PHP_OPCACHE_JIT" = [yY] ]]; then
    cecho "* PHP_OPCACHE_JIT=y: PHP 8.6.0 has OPcache JIT bugs whose fixes are due in PHP 8.6.1" $boldyellow
  fi
  cecho "-------------------------------------------------------------------" $boldyellow
  echo
}

# PHP 8.4+ needs OpenSSL 1.1.1+, but CentOS 7 system OpenSSL is 1.0.2k. Only
# PHP_CUSTOMSSL_FORCE='y' (OpenSSL 1.1.1w in OPENSSL_CUSTOMPATH) can build it, so
# stop before the download instead of failing at PHP configure
php_centos7_openssl_guard() {
  local target="$PHPMUVER"
  [[ "$CENTOS_SEVEN" -eq '7' && "$PHP_CUSTOMSSL_FORCE" != [yY] ]] || return 0
  # NGDEBUG and the legacy 5.7 alias build php-src master (phpng_download)
  [[ "$target" = 'NGDEBUG' || "$target" = '5.7' ]] && target='8.6'
  [[ "$target" =~ ^([0-9]+)\.([0-9]+)$ ]] || return 0
  (( 10#${BASH_REMATCH[1]} * 100 + 10#${BASH_REMATCH[2]} >= 804 )) || return 0
  echo
  cecho "-------------------------------------------------------------------" $boldyellow
  cecho "PHP ${phpver} can not be built on CentOS 7 with system OpenSSL" $boldyellow
  cecho "PHP 8.4+ requires OpenSSL 1.1.1+ and CentOS 7 ships OpenSSL 1.0.2k" $boldyellow
  cecho "Options:" $boldyellow
  cecho "* stay on PHP 8.3 (menu 5, enter 8.3)" $boldyellow
  cecho "* or set PHP_CUSTOMSSL_FORCE='y' in ${CONFIGSCANBASE}/custom_config.inc" $boldyellow
  cecho "  to build PHP against OpenSSL ${OPENSSL_VERSION} in ${OPENSSL_CUSTOMPATH}" $boldyellow
  cecho "  (disables the PHP LDAP and SNMP extensions)" $boldyellow
  cecho "-------------------------------------------------------------------" $boldyellow
  echo
  return 1
}

########################################################################
autodetectinstallextensions() {

PHPEXTDIR_AUTODETECT=$(php_extension_dir)

    if [ -f "$(which figlet)" ]; then
        figlet -ckf standard "PHP: Auto Detect Previous Extensions"
    fi

cecho "----------------------------------------------------" $boldgreen
cecho "Auto reinstalling previously detected PHP extensions" $boldyellow
cecho "----------------------------------------------------" $boldgreen

if [[ "$DETECTMSSQL" = [yY] ]] || [[ "$DETECTMSSQL" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/mssql.so" ]]; then
    cecho "Auto reinstalling previously detected PHP mssql extension" $boldyellow
    php_mssqlinstall
fi

if [[ "$DETECTXCACHE" = [yY] ]] || [[ "$DETECTXCACHE" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/xcache.so" ]]; then
    cecho "Auto reinstalling previously detected Xcache" $boldyellow
    funct_xcachereinstall silent
fi

if [[ "$DETECTAPC" = [yY] ]] || [[ "$DETECTAPC" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/apc.so" ]]; then
    cecho "Auto reinstalling previously detected APC Cache" $boldyellow
    funct_apcreinstall
fi

if [[ "$DETECTIGBINARY" = [yY] ]] || [[ "$DETECTIGBINARY" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/igbinary.so" ]]; then
    cecho "Auto reinstalling previously detected igbinary extension" $boldyellow
    funct_igbinaryinstall
fi

if [[ "$DETECTMEMCACHED" = [yY] ]] || [[ "$DETECTMEMCACHED" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/memcached.so" ]]; then
    cecho "Auto reinstalling previously detected memcached/memcache php extension" $boldyellow
    MEMCACHED_REINSTALL_TRIED=y
    funct_memcachedreinstall || return $?
fi

if [[ "$DETECTREDIS" = [yY] ]] || [[ "$DETECTREDIS" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/redis.so" ]]; then
    cecho "Auto reinstalling previously detected redis PHP extension" $boldyellow
    redisinstall || return $?
fi

if [[ "$DETECTMONGODB" = [yY] ]] || [[ "$DETECTMONGODB" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/mongodb.so" ]]; then
    cecho "Auto reinstalling previously detected MongoDB PHP extension" $boldyellow
    mongodbinstall || return $?
fi

if [[ "$DETECTSWOOLE" = [yY] ]] || [[ "$DETECTSWOOLE" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/swoole.so" ]]; then
    cecho "Auto reinstalling previously detected swoole PHP extension" $boldyellow
    swooleinstall || return $?
fi

if [[ "$DETECTZOPFLI" = [yY] ]] || [[ "$DETECTZOPFLI" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/zopfli.so" ]]; then
    cecho "Auto reinstalling previously detected Zopfli PHP extension" $boldyellow
    zopfliinstall || return $?
fi

if [[ "$DETECTBROTLI" = [yY] ]] || [[ "$DETECTBROTLI" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/brotli.so" ]]; then
    cecho "Auto reinstalling previously detected brotli PHP extension" $boldyellow
    php_ext_brotli || return $?
fi

if [[ "$DETECTLZFOUR" = [yY] ]] || [[ "$DETECTLZFOUR" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/lz4.so" ]]; then
    cecho "Auto reinstalling previously detected lz4 PHP extension" $boldyellow
    php_ext_lzfour || return $?
fi

if [[ "$DETECTLZF" = [yY] ]] || [[ "$DETECTLZF" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/lzf.so" ]]; then
    cecho "Auto reinstalling previously detected lzf PHP extension" $boldyellow
    php_ext_lzf || return $?
fi

if [[ "$DETECTZSTD" = [yY] ]] || [[ "$DETECTZSTD" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/zstd.so" ]]; then
    cecho "Auto reinstalling previously detected zstd PHP extension" $boldyellow
    php_ext_zstd || return $?
fi

if [[ "$DETECTOPCACHE" = [yY] ]]; then
  # ZOPCACHE_OVERRIDE=y allows you to override PHP 5.5-7.x's inbuilt included
  # Zend Opcache version with one available from pecl site
  if [[ "$PHPMUVER" = 5.[234] || "$ZOPCACHE_OVERRIDE" = [yY] ]]; then
    cecho "Auto reinstalling previously detected Zend Opcache" $boldyellow
    zopcachereinstall
  fi
fi

if [[ "$DETECTMAILPARSE" = [yY] ]] || [[ "$DETECTMAILPARSE" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/mailparse.so" ]]; then
    cecho "Auto reinstalling previously detected mailparse extension" $boldyellow
    mailparseinstall || return $?
fi

if [[ "$DETECTIMAP" = [yY] ]]; then
    phpimap_pecl_install || return $?
fi

if [[ "$DETECTIMAGICK" = [yY] ]] || [[ "$DETECTIMAGICK" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/imagick.so" ]]; then
    cecho "Auto reinstalling previously detected imagemagick extension" $boldyellow
    imagickinstall || return $?
fi

if [[ "$DETECTGEOIP" = [yY] ]] || [[ "$DETECTGEOIP" = [yY] && ! -f "$PHPEXTDIR_AUTODETECT/geoip.so" ]]; then
    cecho "Auto reinstalling previously detected geoip extension" $boldyellow
    geoipphpext || return $?
fi

}

########################################################################
# Menu 5 builds PHP even when tools/php-libs-versionlock.sh update fails: the
# script keeps the PHP libraries locked at their installed versions, so the
# build uses those. Shown after the update and again after the build.
php_libs_update_warn() {
  [[ "${PHP_LIBS_UPDATE_STATUS:-0}" -ne 0 ]] || return 0
  cecho "WARNING: php-libs-versionlock.sh update failed (status $PHP_LIBS_UPDATE_STATUS), PHP libraries were not updated" $boldyellow
  cecho "  PHP is built against the versions already installed, which stay version locked." $boldyellow
  cecho "  Fix the error that update printed, then rerun centmin.sh menu 5 to update them." $boldyellow
}

########################################################################
funct_phpupgrade() {
  local status
  # PHP builds never install from the MariaDB repo, so a broken or blocked
  # MariaDB mirror must not fail PHP dependency installs
  yum() { command yum --disablerepo=mariadb "$@"; }
  dnf() { command dnf --disablerepo=mariadb "$@"; }
  php_upgrade_main "$@"
  status=$?
  unset -f yum dnf
  return "$status"
}

php_upgrade_main() {
    CLI_PHP_VER="$1"
    ENABLE_EXT_OVERRIDE="$2"
    phpredis_igbinary_validate || return $?
    axelsetup

    if [[ "$ENABLE_EXT_OVERRIDE" = 'all' ]]; then
        AUTODETECPHP_OVERRIDE='y'
    fi
    if [ -f "$(which figlet)" ]; then
        figlet -ckf standard "PHP: Upgrade"
    fi

    if [ "${MACHINE_TYPE}" == 'x86_64' ];
    then
        ARCH='x86_64'
    else
        ARCH='i386'
    fi

# Set LIBDIR
if [ "${ARCH}" == 'x86_64' ];
then
    LIBDIR='lib64'
else
    LIBDIR='lib'
fi

echo " "
if [[ "$UALL" = 'y' || "$CLI_PHP_VER" ]]; then 
    key='y'
else
    read -ep "PHP Upgrade/Downgrade - Would you like to continue? [y/n] " key
    if [[ "$key" = [nN] ]];
    then
        exit 0
    fi
fi # UALL

DIR_TMP="$DIR_TMP"
if [ ! -d "$DIR_TMP" ]; then
mkdir "$DIR_TMP"
fi

funct_mktempfile

if [[ "$UALL" = 'y' ]]; then
    phpver=$(php-config --version)
    if [[ ! "$phpver" =~ ^[0-9]+\.[0-9]+\.[0-9]+ ]]; then
        echo
        echo "error: could not detect the installed PHP version (php-config --version)"
        echo "run centmin.sh menu 5 and enter the PHP version to build instead"
        echo
        return 1
    fi
    # PHPMUVER was only ever assigned on the interactive prompt path below -
    # leaving it empty here made redis extension version selection fall through
    # to the PHP 7.0-7.1 REDISPHPSEVEN_VER fallback and misclassified every
    # same version run as a major upgrade
    PHPMUVER=$(echo "$phpver" | cut -d . -f1,2)
    if [[ "$PHPMUVER" = '8.4' || "$PHPMUVER" = '8.6' ]]; then
        REDISPHP_GIT='y'
        AUTODETECPHP_OVERRIDE='y'
    fi
    overwritephpfpmconf='n'
    lessphpmem='y'
elif [[ "$CLI_PHP_VER" ]]; then
    phpver="$CLI_PHP_VER"
    PHPMUVER=$(echo "$phpver" | cut -d . -f1,2)
    if [[ "$PHPMUVER" = '8.4' || "$PHPMUVER" = '8.6' ]]; then
        REDISPHP_GIT='y'
        AUTODETECPHP_OVERRIDE='y'
    fi
    overwritephpfpmconf='n'
    # lessphpmem='y'
else
    if [ -f /usr/local/bin/getphpver ]; then
      display_phpver="$(getphpver 73), $(getphpver 74), $(getphpver 80), $(getphpver 81), $(getphpver 82), $(getphpver 83), $(getphpver 84), $(getphpver 85), $(getphpver 86)"
    else
      display_phpver="7.3.33, 7.4.33, 8.0.30, 8.1.34, 8.2.36, 8.3.37, 8.4.28, 8.5.13, 8.6.0"
    fi
    echo
    echo "----------------------------------------------------------------"
    echo "Install which version of PHP? (i.e. $display_phpver, NGDEBUG)"
    echo "PHP 7.x/7.1.x/7.2.x/7.3.x is GA Stable but still may have broken PHP extensions."
    echo "NGDEBUG is PHP 8.6 dev builds minus incompatible PHP extensions"
    echo "----------------------------------------------------------------"
    echo
    echo "Current PHP Version: $(php-config --version)"
    # display latest PHP version available for current detected
    # PHP major version branch
    if [ ! -f /usr/local/bin/get-php-ver ]; then
        wget -q -4 https://github.com/centminmod/get-php-versions/raw/master/get-php-ver.sh -O /usr/local/bin/getphpver
        chmod +x /usr/local/bin/getphpver
    elif [ -f /usr/local/bin/get-php-ver ]; then
        wget -q -4 https://github.com/centminmod/get-php-versions/raw/master/get-php-ver.sh -O /usr/local/bin/getphpver
        chmod +x /usr/local/bin/getphpver
    fi
    if [ -f /usr/local/bin/getphpver ]; then
        getlatest_phpbranch=$(php-config --version | awk  -F '.' '{print $1$2}')
        if [[ "$getlatest_phpbranch" = '86' ]]; then
            getlatest_phpbranchver=$(getphpver 8 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '85' ]]; then
            getlatest_phpbranchver=$(getphpver 8 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '84' ]]; then
            getlatest_phpbranchver=$(getphpver 8 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '83' ]]; then
            getlatest_phpbranchver=$(getphpver 8 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '82' ]]; then
            getlatest_phpbranchver=$(getphpver 8 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '81' ]]; then
            getlatest_phpbranchver=$(getphpver 8 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '80' ]]; then
            getlatest_phpbranchver=$(getphpver 8 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '74' ]]; then
            getlatest_phpbranchver=$(getphpver 7 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '73' ]]; then
            getlatest_phpbranchver=$(getphpver 7 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '72' ]]; then
            getlatest_phpbranchver=$(getphpver 7 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '71' ]]; then
            getlatest_phpbranchver=$(getphpver 7 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '70' ]]; then
            getlatest_phpbranchver=$(getphpver 7 | xargs | sed -e 's| |, |g')
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '56' ]]; then
            getlatest_phpbranchver=$(getphpver 56)
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        elif [[ "$getlatest_phpbranch" = '55' ]]; then
            getlatest_phpbranchver=$(getphpver 55)
            echo "Latest PHP Version Installable: $getlatest_phpbranchver"
        else
            echo "Can Not Determine Latest PHP Version Installable:"
            getphpver
        fi
    fi
    PHP_AUTOOPENSSLCHECK=$(nginx -V 2>&1 | grep -Eo "$OPENSSL_VERSION")
    if [ "$PHP_AUTOOPENSSLCHECK" ]; then
        php_customssl_run_nginx_notify='n'
    else
        php_customssl_run_nginx_notify='y'
    fi
    if [[ "$php_customssl_run_nginx_notify" = [yY] && "$PHP_CUSTOMSSL" = [yY] && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
        echo
        echo "You are using PHP_CUSTOMSSL='y'. Detected new/different OpenSSL version"
        echo "is available. Please run centmin.sh menu option 4 to update Nginx's"
        echo "OpenSSL version first. Then run centmin.sh menu option 5 to update PHP"
        echo
        exit 1
    fi
    echo
    read -ep "Enter PHP Version number you want to upgrade/downgrade to: " phpver
    # if user incorrectly enters PHP version without minor version i.e. 8.0 instead
    # of 8.0.30 try to use getphpver to get the latest PHP version within that branch
    declare -A php_versions
    php_versions=(
        ['8.6']='86'
        ['8.5']='85'
        ['8.4']='84'
        ['8.3']='83'
        ['8.2']='82'
        ['8.1']='81'
        ['8.0']='80'
        ['7.4']='74'
        ['7.3']='73'
        ['7.2']='72'
        ['7.1']='71'
        ['7.0']='70'
        ['5.6']='56'
    )
    
    # Check if the entered version is in the array
    if [[ -n ${php_versions[$phpver]} ]]; then
        # Get full PHP version; use it only if the lookup returned X.Y.Z
        # (an empty or failed lookup otherwise replaced the entered version with "")
        phpver_full=$(getphpver ${php_versions[$phpver]})
        if [[ "$phpver_full" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
            phpver="$phpver_full"
            echo
            echo "Enter full PHP version next time i.e. $phpver"
            echo "Setting upgrade PHP version as $phpver"
        else
            echo
            echo "could not look up the latest PHP $phpver release, enter the full version i.e. ${phpver}.x"
        fi
    fi
    PHPMUVER=$(echo "$phpver" | cut -d . -f1,2)
    echo
    # validate php version format is 7.3.x and not 7.3
    phpver_formatcheck="$(echo "$phpver" | grep '[0-9].[0-9].[0-9]')"
    if [[ ! "$phpver_formatcheck" && "$phpver" != 'NGDEBUG' ]]; then
        echo
        echo "error: invalid php version format entered you entered: $phpver"
        echo
        echo "correct exact format example is 7.3.17 not 7.3"
        echo "latest php versions are listed at https://php.net/"
        echo
        read -ep "Enter PHP Version number you want to upgrade/downgrade to: " phpver
        echo
    fi
    PHPMUVER=$(echo "$phpver" | cut -d . -f1,2)
    if [[ "$CENTOS_NINE" -eq '9' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPMUVER" = '7.4' || "$PHPMUVER" = '8.0' ]]; then
        # note for EL9 PHP 7.4/8.0 for OpenSSL 3.0 system compatibility
        echo
        echo "#####################################################################"
        echo "         EL9 OpenSSL 3.0 Compatibility Note"
        echo "#####################################################################"
        echo "Detected EL9 system running OpenSSL 3.0 system library ..."
        echo "PHP 7.4 and PHP 8.0 officially do not support OpenSSL 3.0"
        echo "For EL9 systems using OpenSSL 3.0, minimum PHP 8.1 version"
        echo "is required. However, Centmin Mod has patched PHP 7.4.33 and"
        echo "PHP 8.0 workarounds to be able to compile on EL9 OpenSSL 3.0."
        echo "This may not be 100% and is provided as is."
        echo
        echo "If you need PHP <=8.0, you should use EL8 systems with OpenSSL 1.1.1"
        echo "#####################################################################"
        echo
    fi
    if [[ "$REDIS_PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.4' || "$REDIS_PHPCURRENTVER" = '8.6' || "$PHPMUVER" = '8.6' ]]; then
        REDISPHP_GIT='y'
        AUTODETECPHP_OVERRIDE='y'
    fi
    read -ep "Do you still want to continue? [y/n] " phpfpm_stillcont
    if [[ "$phpfpm_stillcont" = [nN] ]];then
        exit 0
    fi
    # PHP 7.4 & PHP 8.0 EL9 OpenSSL compatibility routines remove the directory
    # if it exists so a fresh PHP directory can always be patched
    if [[ "$CENTOS_NINE" -eq '9' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPMUVER" = '7.4' || "$PHPMUVER" = '8.0' ]]; then
        echo
        echo "----------------------------------------------------------------"
        echo "EL9 PHP 7.4/8.0 compatibility..."
        rm -rf "${DIR_TMP}/php-${phpver}"
    fi
    echo
    echo "----------------------------------------------------------------"
    echo "existing php.ini will be backed up at /usr/local/lib/php.ini-oldversion_$DT"
    
    # only prompt for php-fpm.conf overwrite if the existing /usr/local/nginx/conf/php.conf file
    # differs from the current centmin mod template file
    if [[ -f /usr/local/nginx/conf/php.conf && -f "$CUR_DIR/config/nginx/php.conf" ]]; then
        diff -u /usr/local/nginx/conf/php.conf "$CUR_DIR/config/nginx/php.conf" &>/dev/null
        PHPCONF_DIFFCHECK=$?
    else
        PHPCONF_DIFFCHECK=1
    fi
    if [[ "$PHPCONF_DIFFCHECK" != '0' && "$PHP_OVERWRITECONF" = [yY] ]]; then
        echo "Want to update to latest php.conf & php-fpm.conf ? (overwrites will auto backup existing files)"
        echo "existing php.conf will be backed up to /usr/local/nginx/conf/php.conf-oldversion_$DT"
        echo "existing php-fpm.conf will be backed up to /usr/local/etc/php-fpm.conf-oldversion_$DT"
        echo "----------------------------------------------------------------"
        read -ep "Update & overwrite your existing php.conf & php-fpm.conf [y/n]: " overwritephpfpmconf
        echo "----------------------------------------------------------------"
    else
        echo "----------------------------------------------------------------"
        overwritephpfpmconf=n
    fi
    
    # switch to auto calculate system memory instead of prompting for user input
    IS_PHPLOWMEM='2097152'
    CHECK_PHPLOWMEM=$(expr $TOTALMEM \< $IS_PHPLOWMEM)
    if [ "$CHECK_PHPLOWMEM" == "1" ]; then
        lessphpmem=y
    fi
fi # UALL

php_centos7_openssl_guard || exit 1

## grab newer custom written htpasswd.sh as well
gethtpasswdsh

PHPCURRENTVER=$(php-config --version | cut -d . -f1,2)
PHPMU_ALPHAVER=$(echo "$phpver")

    phpng_download
    if cmm_php_fatal_pending; then
        exit 1
    fi
    php86_upgrade_notice pre
    php_ext_missing_so_ini_restore
    # one memcached build attempt per menu 5 run (the menu loop can run menu 5 again)
    MEMCACHED_REINSTALL_TRIED=n
    autodetectextensions
    zopcacheupgrade
    #addmysql_legacy

    echo "*************************************************"
    cecho "* Upgrading PHP" $boldgreen
    echo "*************************************************"

    # if you set /etc/centminmod/custom_config.inc file to
    # PHP_UPDATEMAINTENANCE=y
    # then whenever you run php upgrade, you put all sites
    # on server into 503 maintenance mode first and once
    # updated, disable 503 maintenance mod after
    if [[ "$PHP_UPDATEMAINTENANCE" = [yY] ]]; then
        if [ -f /usr/bin/sitestatus ]; then
            /usr/bin/sitestatus off
        fi
    fi

funct_centos6check

  if [[ "$PHPMUVER" = 5.3 ]]; then
    if [ ! -f /usr/bin/autoconf-2.13 ]; then
        yum -y -q install autoconf213
    fi
    export PHP_AUTOCONF=/usr/bin/autoconf-2.13
    export PHP_AUTOHEADER=/usr/bin/autoheader-2.13
  else
    export PHP_AUTOCONF=/usr/bin/autoconf
    export PHP_AUTOHEADER=/usr/bin/autoheader
  fi

    cd "$DIR_TMP"

if [ "$(rpm -qa | grep '^php*' | egrep -v 'phonon-backend-gstreamer|php56|php70|php71|php72|php73|php74|php80|php81|php82|php83|php84')" ]; then
    # IMPORTANT Erase any PHP installations first, otherwise conflicts may arise
    echo "yum -y erase php*"
    yum -y erase php*
fi
    if [[ "$PHPNG_YES" != [yY] ]]; then
        phpgeolocation
    
        if [ -f "$(which figlet)" ]; then
            figlet -ckf standard "PHP: Download"
        fi
    
        cd "$DIR_TMP"
        PHPTARBALL_FILE="php-${phpver}.tar.${PHPEXTSION}"
        if cmm_archive_valid "$PHPTARBALL_FILE"; then
            cecho "${PHPTARBALL_FILE} found and verified, skipping download..." $boldgreen
        else
            rm -f "$PHPTARBALL_FILE" "${PHPTARBALL_FILE}.cmmpart"
            while IFS= read -r m; do
                [ -n "$m" ] || continue
                $DOWNLOADAPP_PHP "${m}/distributions/${PHPTARBALL_FILE}" \
                  -o "${PHPTARBALL_FILE}.cmmpart" || { rm -f "${PHPTARBALL_FILE}.cmmpart"; continue; }
                # validate FIRST, promote SECOND (same reasoning as the install path)
                cmm_archive_valid "${PHPTARBALL_FILE}.cmmpart" || { rm -f "${PHPTARBALL_FILE}.cmmpart"; continue; }
                mv -f "${PHPTARBALL_FILE}.cmmpart" "$PHPTARBALL_FILE"
                PHPUPGRADE_MIRRORURL="$m"
                break
            done <<< "$(cmm_php_mirror_list)"
            rm -f "${PHPTARBALL_FILE}.cmmpart"
            if ! cmm_archive_valid "$PHPTARBALL_FILE"; then
                cmm_php_fatal "php-${phpver} source unavailable or corrupt on all mirrors"
                exit 1
            fi
        fi
        rm -rf "${DIR_TMP}/php-${phpver}"
        tar $PHPTAR_FLAGS "$PHPTARBALL_FILE"
        if [ $? -ne 0 ] || [ ! -f "${DIR_TMP}/php-${phpver}/main/php_version.h" ]; then
            cmm_php_fatal "php-${phpver} extraction failed or source tree incomplete"
            exit 1
        fi
    fi

    cd "${DIR_TMP}/php-${phpver}" || { cmm_php_fatal "php-${phpver} source dir missing at compile phase"; exit 1; }
    PHPVER_ID=$(awk '/PHP_VERSION_ID/ {print $3}' ${DIR_TMP}/php-${phpver}/main/php_version.h)
    echo "PHP VERSION ID: $PHPVER_ID"

##############################################
# begin update php.ini

echo ""
echo "*************************************************"
cecho "* Updating php.ini... " $boldgreen
echo "*************************************************"
echo "old php.ini will be saved at /usr/local/lib/php.ini-oldversion_$DT"
echo "if you have modified your old php.ini i.e. installed and loaded"
echo "APC, Xcache, Memcache or Suhosin - please re-install them after php upgrade"
echo "..."

    \cp -f /usr/local/lib/php.ini /usr/local/lib/php.ini-oldversion_$DT
    \cp -f php.ini-production /usr/local/lib/php.ini
    chmod 644 /usr/local/lib/php.ini

phpsededit
phptuning

PHPDIFF=$(diff /usr/local/lib/php.ini /usr/local/lib/php.ini-oldversion_$DT)
echo ""
if [ ! -z "$PHPDIFF" ]; then
echo "checking updated php.ini compared to old /usr/local/lib/php.ini-oldversion_$DT"
echo "please note the following differences: "
echo "if APC, Xcache, Memcache, Suhosin or FFMPEG Extensions are listed please re-install them"
echo ""
echo "--------------------------------------------------------------------------------------------"
diff /usr/local/lib/php.ini "/usr/local/lib/php.ini-oldversion_$DT"
echo "--------------------------------------------------------------------------------------------"
echo ""
    echo "*************************************************"
echo "Automatically continuing upgrade in 4 seconds..."
    echo "*************************************************"
sleep 4
echo ""
fi # PHPDIFF

# end update php.ini
##############################################

    make clean

    php_patches

    if [[ "$CENTOS_SIX" -eq '6' ]]; then
        # PHP 7.3.0 + centos 6 issue https://community.centminmod.com/posts/69561/
        if [ ! -f /usr/bin/autoconf268 ]; then
            echo "yum -q -y install autoconf268"
            yum -q -y install autoconf268
        fi
        if [ -f /usr/bin/autoconf268 ]; then
            export PHP_AUTOCONF=/usr/bin/autoconf268
            export PHP_AUTOHEADER=/usr/bin/autoheader268
        fi
    fi

    ./buildconf --force
    
    if [ ! -d fpm-build ]; then
    mkdir fpm-build 
    fi
    
    cd fpm-build

    make clean
    make distclean
    rm -f config.cache

    #mkdir -p /usr/${LIBDIR}/mysql
    #ln -s /usr/${LIBDIR}/libmysqlclient.so /usr/${LIBDIR}/mysql/libmysqlclient.so

    # unlock and update the non-base repo packages PHP links against so this
    # build uses their current versions; locked again after a successful build
    PHP_LIBS_UPDATE_STATUS=0
    if [[ "$PHP_LIBS_VERSIONLOCK" = [yY] && -f "${SCRIPT_DIR}/tools/php-libs-versionlock.sh" ]]; then
        bash "${SCRIPT_DIR}/tools/php-libs-versionlock.sh" update || PHP_LIBS_UPDATE_STATUS=$?
        php_libs_update_warn
    fi

    if [ -f "$(which figlet)" ]; then
        figlet -ckf standard "PHP: Configure"
    fi

if [[ "$TIME_PHPCONFIGURE" = [yY] ]]; then
    # Keep compiler PATH/LD_LIBRARY_PATH and configure results in this shell.
    funct_phpconfigure > >(awk '{ print strftime("%Y-%m-%d %H:%M:%S"), $0; fflush(); }') 2>&1
    PHPCONFIGURE_ERR=$?
else
    funct_phpconfigure
    PHPCONFIGURE_ERR=$?
fi

################
# error check

  # PHPCONFIGURE_ERR=$?
  if [ "$PHPCONFIGURE_ERR" != 0 ]; then
      echo -e "\n`date`\nError: $PHPCONFIGURE_ERR, PHP configure failed ($SCRIPT_VERSION)\n"
        echo "report errors on the forums at community.centminmod.com/forums/8/"
        echo "with info asked at community.centminmod.com/threads/17857/"
        echo "ensure you're using latest code by running command: cmupdate"
        echo "and retrying centmin.sh menu option 5 first"
        echo
        echo "lscpu"
        lscpu
        echo
        echo "CFLAGS=$CFLAGS"
        echo "CXXFLAGS=$CXXFLAGS"
        echo "GCC_NONNATIVEFLAGS=$GCC_NONNATIVEFLAGS"
        echo
        free -mlt
        echo
        df -hT
        echo
        echo "CPU: $(awk -F ': ' '/^model name/ {print $2}' /proc/cpuinfo | head -n1) ($(grep -c "processor" /proc/cpuinfo))"
        echo
        echo "version increment history"
        tail -5 /etc/centminmod-versionlog
        if [ -d "${SCRIPT_DIR}/.git" ]; then
            echo
            echo "last Centmin Mod local git commit entry"
            pushd "${SCRIPT_DIR}"
            git log --numstat --pretty="%n%h %an %aD %n%s" --shortstat -1
            popd
        fi
    echo
    echo "$(date): Upgrade log at: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
    echo
    echo "$(date): PHP Patch log at: ${CENTMINLOGDIR}/patch_php_${DT}.log"
    echo
    echo "$(date): PHP config.log at: ${DIR_TMP}/php-${phpver}/fpm-build/config.log"
    echo
      exit "$PHPCONFIGURE_ERR"
  else
      echo -e "\n`date`\nSuccess: PHP configure ok\n"
        # cmservice php-fpm restart
        # journalctl -xe -u php-fpm --no-pager | tail -20
  fi

# error check
################

# separate make threads for PHP compiles
if [ -f /proc/user_beancounters ]; then
    # CPUS='1'
    # MAKETHREADS_PHP=" -j$CPUS"
    # speed up make
    CPUS_MAKEPHP=$(grep -c "processor" /proc/cpuinfo)
    if [[ "$CPUS_MAKEPHP" -gt '8' ]]; then
        CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP+2" | bc)
    elif [[ "$CPUS_MAKEPHP" -eq '8' ]]; then
        CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP+1" | bc)
    else
        CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
    fi
    MAKETHREADS_PHP=" -j$CPUS_MAKEPHP"
else
    # speed up make
    CPUS_MAKEPHP=$(grep -c "processor" /proc/cpuinfo)
    if [[ "$CPUS_MAKEPHP" -gt '8' ]]; then
        CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP+2" | bc)
    elif [[ "$CPUS_MAKEPHP" -eq '8' ]]; then
        CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP+1" | bc)
    else
        CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
    fi
    MAKETHREADS_PHP=" -j$CPUS_MAKEPHP"
fi

if [[ "$(grep -c "processor" /proc/cpuinfo)" -lt '2' ]]; then
  # Disable PGO if less than 2 cpu threads
  PHP_PGO='n'
fi
if [[ "$PHP_PGO_ALWAYS" = [yY] ]]; then
  # override above greater than 2 cpu only PHP PGO enabling
  # so when PHP_PGO_ALWAYS='y' set, you can even do PHP PGO
  # compilations when you have 1 cpu detected
  PHP_PGO='y'
fi

    if [ -f "$(which figlet)" ]; then
        figlet -ckf standard "PHP: Make"
    fi
    echo "PHPMUVER = $PHPMUVER"
    echo "PHP_PGO = $PHP_PGO"
    if [[ "$PHP_PGO" = [yY] ]] && [[ "$PHPMUVER" = '7.0' || "$PHPMUVER" = '7.1' || "$PHPMUVER" = '7.2' || "$PHPMUVER" = '7.3' || "$PHPMUVER" = '7.4' || "$PHPMUVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPVER_ID" -ge '80000' ]]; then
        echo "make${MAKETHREADS_PHP} prof-gen"
        time make${MAKETHREADS_PHP} prof-gen || { echo "ERROR: PHP PGO prof-gen failed; installation stopped." >&2; exit 1; }
        if [ ! -d "$DIR_TMP/php_pgo_training_scripts" ]; then
            pushd "$DIR_TMP"
            time git clone -b cmm https://github.com/centminmod/php_pgo_training_scripts php_pgo_training_scripts
            # time git clone https://github.com/01org/php_pgo_training_scripts php_pgo_training_scripts
            popd
            GET_ROOT_PASS=$(awk -F "=" '/password/ {print $2}' /root/.my.cnf | sed -e "s|'||g")
            sed -i "s|define('DB_PASSWORD', 'root');|define('DB_PASSWORD', '$GET_ROOT_PASS');|" "$DIR_TMP/php_pgo_training_scripts/constants.php"
            ./sapi/cli/php "$DIR_TMP/php_pgo_training_scripts/init.php"
            echo "time ./sapi/cgi/php-cgi -T80 ../Zend/bench.php"
            time ./sapi/cgi/php-cgi -T80 ../Zend/bench.php
            echo "time ./sapi/cgi/php-cgi -T40 ../Zend/micro_bench.php"
            time ./sapi/cgi/php-cgi -T40 ../Zend/micro_bench.php
            echo "./sapi/cgi/php-cgi -T100 "$DIR_TMP/php_pgo_training_scripts/index.php""
            time ./sapi/cgi/php-cgi -T100 "$DIR_TMP/php_pgo_training_scripts/index.php"
            if [ -f "$PHPPGO_INDEXPATH" ]; then
                echo "./sapi/cgi/php-cgi -T100 "$PHPPGO_INDEXPATH""
                time ./sapi/cgi/php-cgi -T100 "$PHPPGO_INDEXPATH"
            fi
            if [ -f "$PHPPGO_INDEXPATH_TWO" ]; then
                echo "./sapi/cgi/php-cgi -T100 "$PHPPGO_INDEXPATH_TWO""
                time ./sapi/cgi/php-cgi -T100 "$PHPPGO_INDEXPATH_TWO"
            fi
            if [ -f "$PHPPGO_INDEXPATH_THREE" ]; then
                echo "./sapi/cgi/php-cgi -T100 "$PHPPGO_INDEXPATH_THREE""
                time ./sapi/cgi/php-cgi -T100 "$PHPPGO_INDEXPATH_THREE"
            fi
            if [ -f "$PHPPGO_INDEXPATH_FOUR" ]; then
                echo "./sapi/cgi/php-cgi -T100 "$PHPPGO_INDEXPATH_FOUR""
                time ./sapi/cgi/php-cgi -T100 "$PHPPGO_INDEXPATH_FOUR"
            fi
            echo "pgophpbench"
            pgophpbench
            if [ -f "${DIR_TMP}/phpbench/phpbench.php" ]; then
              echo "./sapi/cgi/php-cgi -T10 ${DIR_TMP}/phpbench/phpbench.php"
              time ./sapi/cgi/php-cgi -T10 "${DIR_TMP}/phpbench/phpbench.php"
            fi
            if [ -f /opt/phpbench/detailed_benchmark.php ]; then
              echo "./sapi/cgi/php-cgi -T20 /opt/phpbench/detailed_benchmark.php"
              time ./sapi/cgi/php-cgi -T20 /opt/phpbench/detailed_benchmark.php
            fi
        elif [ -d "$DIR_TMP/php_pgo_training_scripts" ]; then
            if [[ ! "$(git --git-dir=$DIR_TMP/php_pgo_training_scripts/.git/ log -1 2>&1 | grep -o 'php 8 support fix')" ]]; then
              rm -rf "$DIR_TMP/php_pgo_training_scripts"
              pushd "$DIR_TMP"
              time git clone -b cmm https://github.com/centminmod/php_pgo_training_scripts php_pgo_training_scripts
              popd
            fi
            pushd "$DIR_TMP/php_pgo_training_scripts"
            git stash
            git pull
            popd
            GET_ROOT_PASS=$(awk -F "=" '/password/ {print $2}' /root/.my.cnf | sed -e "s|'||g")
            sed -i "s|define('DB_PASSWORD', 'root');|define('DB_PASSWORD', '$GET_ROOT_PASS');|" "$DIR_TMP/php_pgo_training_scripts/constants.php"
            ./sapi/cli/php "$DIR_TMP/php_pgo_training_scripts/init.php"
            echo "time ./sapi/cgi/php-cgi -T2,${PHP_PGO_TRAINRUNS} ../Zend/bench.php"
            time ./sapi/cgi/php-cgi -T2,${PHP_PGO_TRAINRUNS} ../Zend/bench.php
            echo "time ./sapi/cgi/php-cgi -T2,${PHP_PGO_TRAINRUNS} ../Zend/micro_bench.php"
            time ./sapi/cgi/php-cgi -T2,${PHP_PGO_TRAINRUNS} ../Zend/micro_bench.php
            echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$DIR_TMP/php_pgo_training_scripts/index.php""
            time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$DIR_TMP/php_pgo_training_scripts/index.php"
            if [ -f "$PHPPGO_INDEXPATH" ]; then
                echo "./sapi/cgi/php-cgi -T80 "$PHPPGO_INDEXPATH""
                time ./sapi/cgi/php-cgi -T80 "$PHPPGO_INDEXPATH"
            fi
            if [ -f "$PHPPGO_INDEXPATH_TWO" ]; then
                echo "./sapi/cgi/php-cgi -T80 "$PHPPGO_INDEXPATH_TWO""
                time ./sapi/cgi/php-cgi -T80 "$PHPPGO_INDEXPATH_TWO"
            fi
            if [ -f "$PHPPGO_INDEXPATH_THREE" ]; then
                echo "./sapi/cgi/php-cgi -T80 "$PHPPGO_INDEXPATH_THREE""
                time ./sapi/cgi/php-cgi -T80 "$PHPPGO_INDEXPATH_THREE"
            fi
            if [ -f "$PHPPGO_INDEXPATH_FOUR" ]; then
                echo "./sapi/cgi/php-cgi -T80 "$PHPPGO_INDEXPATH_FOUR""
                time ./sapi/cgi/php-cgi -T80 "$PHPPGO_INDEXPATH_FOUR"
            fi
            echo "pgophpbench"
            pgophpbench
            if [ -f "${DIR_TMP}/phpbench/phpbench.php" ]; then
              echo "./sapi/cgi/php-cgi -T10 ${DIR_TMP}/phpbench/phpbench.php"
              time ./sapi/cgi/php-cgi -T10 "${DIR_TMP}/phpbench/phpbench.php"
            fi
            if [ -f /opt/phpbench/detailed_benchmark.php ]; then
              echo "./sapi/cgi/php-cgi -T20 /opt/phpbench/detailed_benchmark.php"
              time ./sapi/cgi/php-cgi -T20 /opt/phpbench/detailed_benchmark.php
            fi
        fi
        echo "make prof-clean"
        time make prof-clean || { echo "ERROR: PHP PGO prof-clean failed; installation stopped." >&2; exit 1; }
        echo "make${MAKETHREADS_PHP} prof-use"
        time make${MAKETHREADS_PHP} prof-use || { echo "ERROR: PHP PGO prof-use failed; installation stopped." >&2; exit 1; }
    else
        echo "make${MAKETHREADS_PHP}"
        time make${MAKETHREADS_PHP}
    fi

################
# error check

  ERR=$?
    sar_call
  if [ $ERR != 0 ]; then
    echo -e "\n`date`\nError: $ERR, PHP make failed ($SCRIPT_VERSION)\n"
        echo "lscpu"
        lscpu
        echo
        echo "CFLAGS=$CFLAGS"
        echo "CXXFLAGS=$CXXFLAGS"
        echo "GCC_NONNATIVEFLAGS=$GCC_NONNATIVEFLAGS"
        echo
        echo "report errors on the forums at community.centminmod.com/forums/8/"
        echo "with info asked at community.centminmod.com/threads/17857/"
        echo "ensure you're using latest code by running command: cmupdate"
        echo "and retrying centmin.sh menu option 5 first"
        echo
        free -mlt
        echo
        df -hT
        echo
        echo "CPU: $(awk -F ': ' '/^model name/ {print $2}' /proc/cpuinfo | head -n1) ($(grep -c "processor" /proc/cpuinfo))"
        echo
        echo "version increment history"
        tail -5 /etc/centminmod-versionlog
        if [ -d "${SCRIPT_DIR}/.git" ]; then
            echo
            echo "last Centmin Mod local git commit entry"
            pushd "${SCRIPT_DIR}"
            git log --numstat --pretty="%n%h %an %aD %n%s" --shortstat -1
            popd
        fi
    echo
    echo "$(date): Upgrade log at: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
    echo
    echo "$(date): PHP Patch log at: ${CENTMINLOGDIR}/patch_php_${DT}.log"
    echo
    echo "$(date): PHP config.log at: ${DIR_TMP}/php-${phpver}/fpm-build/config.log"
    echo
      exit
  else
      echo -e "\n`date`\nSuccess: PHP make ok\n"
      # cmservice php-fpm restart
      # journalctl -xe -u php-fpm --no-pager | tail -20
  fi

# error check
################

    if [[ "$PHPMAKETEST" = [yY] ]]; then
      figlet -ckf standard "PHP: Make Test"
      time make TEST_PHP_ARGS="-j$(nproc) -q" test | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}-php-upgrade-make-test.log"
      sar_call
    fi

    if [ -f "$(which figlet)" ]; then
        figlet -ckf standard "PHP: Make Install"
    fi

    echo "make install"
    if [[ "$FPM_PHPFPM_INSTALLDIR_ENABLE" = [yY] ]]; then
      echo
      rm -rf "$FPM_PHPFPM_INSTALLDIR"
      mkdir -p "$FPM_PHPFPM_INSTALLDIR"
      echo "time make install INSTALL_ROOT=$FPM_PHPFPM_INSTALLDIR"
      time make install INSTALL_ROOT="$FPM_PHPFPM_INSTALLDIR"
      FPM_PHPFPM_INSTALLDIR_ERR=$?
      if [[ "$STRIPPHP" = [yY] && "$PHPDEBUGMODE" != [yY] ]]; then
          echo
          echo "strip PHP binary..."
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php-cgi
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/sbin/php-fpm
          echo
          strip -s ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php
          strip -s ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php-cgi
          strip -s ${FPM_PHPFPM_INSTALLDIR}/usr/local/sbin/php-fpm
          echo
          echo "after strip PHP binary..."
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php-cgi
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/sbin/php-fpm
          echo
      fi
    fi
    time make install
    ERR=$?

if [[ "$STRIPPHP" = [yY] && "$PHPDEBUGMODE" != [yY] ]]; then
    echo
    echo "strip PHP binary..."
    ls -lah /usr/local/bin/php
    ls -lah /usr/local/bin/php-cgi
    ls -lah /usr/local/sbin/php-fpm
    echo
    echo "backup before strip PHP binary..."
    \cp -af /usr/local/bin/php /usr/local/bin/php-b4strip 
    \cp -af /usr/local/bin/php-cgi /usr/local/bin/php-cgi-b4strip 
    \cp -af /usr/local/sbin/php-fpm /usr/local/sbin/php-fpm-b4strip 
    strip -s /usr/local/bin/php
    strip -s /usr/local/bin/php-cgi
    strip -s /usr/local/sbin/php-fpm
    echo
    echo "after strip PHP binary..."
    ls -lah /usr/local/bin/php
    ls -lah /usr/local/bin/php-cgi
    ls -lah /usr/local/sbin/php-fpm
    echo
fi

################
# error check

    sar_call
  if [ $ERR != 0 ]; then
    echo -e "\n`date`\nError: $ERR, PHP wasn't installed properly ($SCRIPT_VERSION)\n"
        echo "report errors on the forums at community.centminmod.com/forums/8/"
        echo "with info asked at community.centminmod.com/threads/17857/"
        echo "ensure you're using latest code by running command: cmupdate"
        echo "and retrying centmin.sh menu option 5 first"
        echo
        echo "lscpu"
        lscpu
        echo
        echo "CFLAGS=$CFLAGS"
        echo "CXXFLAGS=$CXXFLAGS"
        echo "GCC_NONNATIVEFLAGS=$GCC_NONNATIVEFLAGS"
        echo
        free -mlt
        echo
        df -hT
        echo
        echo "CPU: $(awk -F ': ' '/^model name/ {print $2}' /proc/cpuinfo | head -n1) ($(grep -c "processor" /proc/cpuinfo))"
        echo
        echo "version increment history"
        tail -5 /etc/centminmod-versionlog
        if [ -d "${SCRIPT_DIR}/.git" ]; then
            echo
            echo "last Centmin Mod local git commit entry"
            pushd "${SCRIPT_DIR}"
            git log --numstat --pretty="%n%h %an %aD %n%s" --shortstat -1
            popd
        fi
    echo
    echo "$(date): Upgrade log at: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
    echo
    echo "$(date): PHP Patch log at: ${CENTMINLOGDIR}/patch_php_${DT}.log"
    echo
    echo "$(date): PHP config.log at: ${DIR_TMP}/php-${phpver}/fpm-build/config.log"
    echo
      exit
  else
      echo -e "\n`date`\nSuccess: PHP was installed properly\n"
        echo
        echo
      # Point ini files at the new extension dir before an extension build can fail.
      php_ini_extdir_rewrite || return $?
      # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return $?
      max_spawn_rate_check

        # read -ep "Do you want to update to latest php-fpm.conf ? It will overwrite your existing php-fpm.conf [y/n]: " overwritephpfpmconf

if [[ "$overwritephpfpmconf" = [yY] ]]; then

    # read -ep "Does this server have less than <=2048MB of memory installed ? [y/n]: " lessphpmem
    
    echo
    echo "Backing up existing php-fpm.conf at /usr/local/etc/php-fpm.conf-oldversion_$DT"
    echo "If you have made an custom changes to /usr/local/etc/php-fpm.conf, you will find"
    echo "they still exist in backup at /usr/local/etc/php-fpm.conf-oldversion_$DT"
    
        cp -f /usr/local/etc/php-fpm.conf "/usr/local/etc/php-fpm.conf-oldversion_$DT"
        ls -lhrt /usr/local/etc/ | grep php-fpm.conf
    
    sleep 9
    
    echo
    echo "Backing up existing php.conf at /usr/local/nginx/conf/php.conf-oldversion_$DT"
    echo "If you have made an custom changes to /usr/local/nginx/conf/php.conf, you will find"
    echo "they still exist in backup at /usr/local/nginx/conf/php.conf-oldversion_$DT"
    
        cp -f /usr/local/nginx/conf/php.conf "/usr/local/nginx/conf/php.conf-oldversion_$DT"
        ls -lhrt /usr/local/nginx/conf/ | grep php.conf
        cp -f "$CUR_DIR/config/nginx/php.conf" /usr/local/nginx/conf/php.conf
    
    # recheck whether fastcgi_param GEOIP_ settings in php.conf need to be disabled or enabled
    if [[ "$NGINX_GEOIP" = [yY] ]]; then
        sed -i 's/#fastcgi_param GEOIP_/fastcgi_param GEOIP_/' /usr/local/nginx/conf/php.conf
    else
        sed -i 's/fastcgi_param GEOIP_/#fastcgi_param GEOIP_/' /usr/local/nginx/conf/php.conf
    fi
    
    sleep 12
    
    echo 

    if [[ "$lessphpmem" = [yY] ]]; then  
        echo "$lessphpmem"
        echo -e "\nCopying php-fpm-min.conf /usr/local/etc/php-fpm.conf\n"
        cp -f "$CUR_DIR/config/php-fpm/php-fpm-min.conf" /usr/local/etc/php-fpm.conf
    else
        echo "$lessphpmem"
        echo -e "\nCopying php-fpm.conf /usr/local/etc/php-fpm.conf\n"
        cp -f "$CUR_DIR/config/php-fpm/php-fpm.conf" /usr/local/etc/php-fpm.conf
    fi # lessphpmem

    if [[ "$CENTOS_NINE" -eq '9' ]]; then
      sed -i 's|\/var\/run\/php-fpm\/php-fpm.pid|\/run\/php-fpm\/php-fpm.pid|' /usr/local/etc/php-fpm.conf
    fi

    # account for phpmyadmin.sh created php-fpm unix socket pool support
    if [ -f /usr/local/nginx/conf/phpfpmd/phpfpm_myadmin.conf ]; then
        sed -i 's/;include=\/usr\/local\/nginx\/conf\/phpfpmd\/\*.conf/include=\/usr\/local\/nginx\/conf\/phpfpmd\/\*.conf/g' /usr/local/etc/php-fpm.conf
    fi

    # only auto reinstall PHP extensions when major PHP upgrade version differs
    # from existing installed PHP version
    if [[ "$PHPMUVER" != "$PHPCURRENTVER" ]] || [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
        PHP_MAJORUPGRADE='y'
        autodetectinstallextensions || return $?
    else
        PHP_MAJORUPGRADE='n'
    fi

    if [[ ! -f "${CONFIGSCANDIR}/mssql.ini" || ! -f "${CONFIGSCANDIR}/mongodb.ini" || ! -f "${CONFIGSCANDIR}/swoole.ini" || ! -f "${CONFIGSCANDIR}/zopfli.ini" || ! -f "${CONFIGSCANDIR}/brotli.ini" || ! -f "${CONFIGSCANDIR}/brotli.ini" || ! -f "${CONFIGSCANDIR}/lz4.ini" || ! -f "${CONFIGSCANDIR}/lzf.ini" || ! -f "${CONFIGSCANDIR}/zstd.ini" ]] && [[ "$PHPMSSQL" = [yY] || "$PHPMONGODB" = [yY] || "$PHPSWOOLE" = [yY] || "$PHPZOPFLI" = [yY] || "$PHP_BROTLI" = [yY] || "$PHP_LZFOUR" = [yY] || "$PHP_LZF" = [yY] || "$PHP_ZSTD" = [yY] ]]; then
        autodetectinstallextensions || return $?
    fi

    if [[ "$PHPMUVER" != 'NGDEBUG' ]]; then
        if [[ ! -f "${CONFIGSCANDIR}/redis.ini" && "$PHPREDIS" = [yY] ]]; then
            redisinstall || return $?
        elif [[ "$PHPREDIS" = [yY] ]] && php_ext_so_missing redis; then
            cecho "redis.ini present but redis.so missing - reinstalling redis" $boldyellow
            redisinstall || return $?
        elif [[ -f "${CONFIGSCANDIR}/redis.ini" && "$PHPREDIS" = [nN] ]]; then
            rm -rf "${CONFIGSCANDIR}/redis.ini"
        fi
    fi

else

    # only auto reinstall PHP extensions when major PHP upgrade version differs
    # from existing installed PHP version
    if [[ "$PHPMUVER" != "$PHPCURRENTVER" ]] || [[ "$AUTODETECPHP_OVERRIDE" = [yY] ]]; then
        PHP_MAJORUPGRADE='y'
        autodetectinstallextensions || return $?
    else
        PHP_MAJORUPGRADE='n'
    fi

    if [[ "$PHPMUVER" != 'NGDEBUG' ]]; then
        if [[ ! -f "${CONFIGSCANDIR}/redis.ini" && "$PHPREDIS" = [yY] ]]; then
            redisinstall || return $?
        elif [[ "$PHPREDIS" = [yY] ]] && php_ext_so_missing redis; then
            cecho "redis.ini present but redis.so missing - reinstalling redis" $boldyellow
            redisinstall || return $?
        elif [[ -f "${CONFIGSCANDIR}/redis.ini" && "$PHPREDIS" = [nN] ]]; then
            rm -rf "${CONFIGSCANDIR}/redis.ini"
        fi
    fi
fi # overwritephpfpmconf

# funct_memcachedreinstall writes memcached.ini only once memcached.so is built, and the
# reinstall above needs both a PHP branch change and an existing ini: a build that failed,
# or a menu 5 run that stopped after zopcacheupgrade removed the ini, would otherwise leave
# memcached out for good while PHP_MEMCACHED='y'
if [[ "$PHP_MEMCACHED" = [yY] && "$MEMCACHED_INSTALL" = [yY] && "$PHPMUVER" != 'NGDEBUG' && "$MEMCACHED_REINSTALL_TRIED" != [yY] && ! -f "${CONFIGSCANDIR}/memcached.ini" ]]; then
    cecho "${CONFIGSCANDIR}/memcached.ini missing with PHP_MEMCACHED='y' - reinstalling memcached" $boldyellow
    MEMCACHED_REINSTALL_TRIED=y
    funct_memcachedreinstall || return $?
fi

# A same-version rebuild must also apply changes to the optional Redis serializer.
if [[ "$PHPREDIS" = [yY] && "$PHPMUVER" != 'NGDEBUG' ]] && [[ "$(/usr/local/bin/php-config --vernum)" -ge 70400 ]]; then
    if ! php --ri redis >/dev/null 2>&1 ||
       { [[ "$PHPREDIS_IGBINARY" = [yY] ]] && ! phpredis_igbinary_available; } ||
       { [[ "$PHPREDIS_IGBINARY" != [yY] ]] && phpredis_igbinary_available; }; then
        redisinstall || return $?
    fi
fi

# A PHP rebuild can leave a stale .ini whose .so no longer exists (new
# extension_dir on a major upgrade, or a failed/interrupted build). Every
# reinstall gate above keys off .ini presence only, so those extensions would
# be silently skipped forever. Detect the orphan and repair.
if [[ "$PHP_MAJORUPGRADE" = [nN] ]]; then
  PHP_ORPHANED_EXT=''
  for _cmmext in redis igbinary memcached memcache mongodb swoole zopfli brotli lz4 lzf zstd mailparse imagick imap; do
    # only the imap.ini phpimap_pecl_install wrote (PHPIMAP=y): a hand-made one, or any on PHP 8.3
    # and older (they build imap in), has no imap.so for autodetectinstallextensions to rebuild
    [[ "$_cmmext" = imap ]] && ! { [[ "$PHPIMAP" = [yY] ]] && phpimap_ini_ours; } && continue
    if php_ext_so_missing "$_cmmext"; then
      cecho "orphaned ${CONFIGSCANDIR}/${_cmmext}.ini detected (${_cmmext}.so missing)" $boldyellow
      PHP_ORPHANED_EXT="$PHP_ORPHANED_EXT $_cmmext"
    fi
  done
  if [ -n "$PHP_ORPHANED_EXT" ]; then
    # STALE-FLAG NORMALIZATION (multi-AI review round 1): autodetectextensions
    # (:136-163) leaves DETECTMAILPARSE/DETECTIMAGICK=y even when it just
    # REMOVED their .ini because the user disabled the feature flag - without
    # this, one unrelated orphan would reinstall user-disabled extensions
    [[ "$PHPMAILPARSE" != [yY] ]] && DETECTMAILPARSE=n
    [[ "$PHPIMAGICK" != [yY] ]] && DETECTIMAGICK=n
    cecho "auto reinstalling PHP extensions with orphaned .ini files:${PHP_ORPHANED_EXT}" $boldyellow
    autodetectinstallextensions || return $?
    # POST-REPAIR AUDIT: the extension installers do not reliably propagate
    # build failures - an attempt-only repair would silently leave the same
    # orphan while menu 5 completes normally
    for _cmmext in $PHP_ORPHANED_EXT; do
      if php_ext_so_missing "$_cmmext"; then
        cecho "WARNING: ${_cmmext}.so still missing after reinstall attempt - rebuild manually (e.g. menu 5 / pecl)" $boldyellow
      fi
    done
  fi
  # maxminddb has NO branch in autodetectinstallextensions - repair it directly,
  # otherwise the sweep would re-fire on every future rebuild (permanent loop).
  # Do NOT rm the .ini before the rebuild - geoiptwolite_phpext_install's
  # .so-gated .ini write refreshes it on success and removes the stale .ini
  # itself on a failed build, which is why the post-repair audit below checks
  # the .so directly instead of php_ext_so_missing (that helper needs the .ini
  # to still exist and would stay silent after the failed-build cleanup).
  if [[ "$NGINX_GEOIPTWOLITE" = [yY] ]] && php_ext_so_missing maxminddb; then
    cecho "orphaned maxminddb.ini detected - reinstalling GeoIP2 PHP extension" $boldyellow
    geoiptwolite_phpext_install || return $?
    _cmm_mmdb_extdir=$(/usr/local/bin/php-config --extension-dir 2>/dev/null)
    if [ -n "$_cmm_mmdb_extdir" ] && [ ! -f "${_cmm_mmdb_extdir}/maxminddb.so" ]; then
      cecho "WARNING: maxminddb.so still missing after reinstall attempt - manual rebuild needed" $boldyellow
    fi
    unset _cmm_mmdb_extdir
  fi
  unset _cmmext
fi

zendopcacheextfix

if [ ! -f "${CONFIGSCANDIR}/geoip.ini" ]; then
    # always install geoip module
    if [[ "$PHPGEOIP_ALWAYS" = [yY] && "$PHP_MAJORUPGRADE" = [nN] ]]; then
        geoipphpext || return $?
    fi
elif [ -f "${CONFIGSCANDIR}/geoip.ini" ]; then
    if [[ "$PHPGEOIP_ALWAYS" = [nN] ]]; then
        rm -rf "${CONFIGSCANDIR}/geoip.ini"
    elif [[ "$PHPGEOIP_ALWAYS" = [yY] && "$PHP_MAJORUPGRADE" = [nN] ]]; then
        geoipphpext || return $?
    fi
fi

if [ ! -f "${CONFIGSCANDIR}/imagick.ini" ]; then
    # always install imagemagick module
    if [[ "$PHPIMAGICK_ALWAYS" = [yY] && "$PHP_MAJORUPGRADE" = [nN] ]]; then
        imagickinstall || return $?
    fi
elif [ -f "${CONFIGSCANDIR}/imagick.ini" ]; then
    if [[ "$PHPIMAGICK_ALWAYS" = [nN] ]]; then
        rm -rf "${CONFIGSCANDIR}/imagick.ini"
    elif [[ "$PHPIMAGICK_ALWAYS" = [yY] && "$PHP_MAJORUPGRADE" = [nN] ]]; then
        imagickinstall || return $?
    fi
fi

if [[ ! -f "${CONFIGSCANDIR}/mailparse.ini" && "$PHPMAILPARSE" = [yY] ]]; then
    # install mailparse if PHPMAILPARSE=y
    mailparseinstall || return $?
fi

if [[ "$PHPIMAP" = [yY] ]]; then
    if [[ ! -f "${CONFIGSCANDIR}/imap.ini" && "$PHP_MAJORUPGRADE" = [nN] ]]; then
        # PHPIMAP=y on PHP 8.4+ with no imap.ini yet: build the PECL imap extension
        # (a major version change already ran it through autodetectinstallextensions)
        phpimap_pecl_install || return $?
    fi
elif phpimap_ini_ours; then
    # PHPIMAP=n read after autodetectextensions (the PHP configure step reads custom_config.inc again)
    rm -f "${CONFIGSCANDIR}/imap.ini"
fi

if [[ "$PHPMONGODB" = [nN] ]]; then
    if [ -f "${CONFIGSCANDIR}/mongodb.ini" ]; then
        rm -rf "${CONFIGSCANDIR}/mongodb.ini"
    fi
fi

if [ ! -f "${CONFIGSCANDIR}/zopfli.ini" ]; then
    # always install zopfli module
    if [[ "$PHPZOPFLI_ALWAYS" = [yY] && "$PHP_MAJORUPGRADE" = [nN] ]]; then
        zopfliinstall || return $?
    fi
elif [ -f "${CONFIGSCANDIR}/zopfli.ini" ]; then
    if [[ "$PHPZOPFLI_ALWAYS" = [nN] ]]; then
        rm -rf "${CONFIGSCANDIR}/zopfli.ini"
    elif [[ "$PHPZOPFLI_ALWAYS" = [yY] && "$PHP_MAJORUPGRADE" = [nN] ]]; then
        zopfliinstall || return $?
    fi
fi

if [[ "$PHP_BROTLI" = [nN] ]]; then
    if [ -f "${CONFIGSCANDIR}/brotli.ini" ]; then
        rm -rf "${CONFIGSCANDIR}/brotli.ini"
    fi
fi

if [[ "$PHP_LZFOUR" = [nN] ]]; then
    if [ -f "${CONFIGSCANDIR}/lz4.ini" ]; then
        rm -rf "${CONFIGSCANDIR}/lz4.ini"
    fi
fi

if [[ "$PHP_LZF" = [nN] ]]; then
    if [ -f "${CONFIGSCANDIR}/lzf.ini" ]; then
        rm -rf "${CONFIGSCANDIR}/lzf.ini"
    fi
fi

if [[ "$PHP_ZSTD" = [nN] ]]; then
    if [ -f "${CONFIGSCANDIR}/zstd.ini" ]; then
        rm -rf "${CONFIGSCANDIR}/zstd.ini"
    fi
fi

if [[ "$PHP_MEMCACHE" = [nN] ]]; then
    if [ -f "${CONFIGSCANDIR}/memcache.ini" ]; then
        rm -rf "${CONFIGSCANDIR}/memcache.ini"
    fi
fi

if [[ "$PHP_MEMCACHED" = [nN] ]]; then
    if [ -f "${CONFIGSCANDIR}/memcached.ini" ]; then
        rm -rf "${CONFIGSCANDIR}/memcached.ini"
    fi
fi

if [ ! -f "${CONFIGSCANDIR}/mssql.ini" ]; then
    # always install mssql module
    if [[ "$PHPMSSQL_ALWAYS" = [yY] ]]; then
        php_mssqlinstall
    fi
elif [ -f "${CONFIGSCANDIR}/mssql.ini" ]; then
    if [[ "$PHPMSSQL_ALWAYS" = [nN] ]]; then
        rm -rf "${CONFIGSCANDIR}/mssql.ini"
    fi
fi

if [[ "$PHPMSSQL" = [nN] ]]; then
    if [ -f "${CONFIGSCANDIR}/mssql.ini" ]; then
        rm -rf "${CONFIGSCANDIR}/mssql.ini"
    fi
fi

if [[ "$PHPIONCUBE" = [yY] ]]; then
  if [ -f "$(which figlet)" ]; then
      figlet -ckf standard "Install IonCube Loader"
  fi
    if [ -f "${CM_INSTALLDIR}/addons/ioncube.sh" ]; then
        "${CM_INSTALLDIR}/addons/ioncube.sh"
    fi
elif [ -f "${CONFIGSCANDIR}/ioncube.ini" ]; then
    rm -rf "${CONFIGSCANDIR}/ioncube.ini"
fi

if [[ "$IGBINARY_INSTALL" = [yY] ]]; then
    if [[ -f "${CONFIGSCANDIR}/igbinary.ini" && ! -f "$PHPEXTDIR_AUTODETECT/igbinary.so" ]]; then
        cecho "Reinstalling detected igbinary extension" $boldyellow
        funct_igbinaryinstall
    elif [[ -f "${CONFIGSCANDIR}/igbinary.ini" && "$(php --ri igbinary | awk '/version/ {print $4}' | cut -c1)" -lt '2' ]]; then
        # if igbinary version less than 2.x reinstall igbinary
        cecho "Reinstalling detected igbinary extension" $boldyellow
        funct_igbinaryinstall
    fi
fi

#addmysql_legacyinstall

# pecl mcrypt (1.0.9 and git master) has no PHP 8.6 support yet (stream filter API and
# INI_STR changes), so skip it at/above PHPMCRYPT_MAXVERNUM; the else branch below then
# removes the orphaned mcrypt.ini
if [[ "$PHP_MCRYPTPECL" = [yY] && "$PHPVER_ID" -ge "${PHPMCRYPT_MAXVERNUM:-80600}" ]]; then
  cecho "skipping mcrypt PECL extension - no upstream support for this PHP yet" $boldyellow
  PHP_MCRYPTPECL='n'
fi

if [[ "$PHP_MCRYPTPECL" = [yY] ]] && [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' ]]; then
    echo "PHP_MCRYPTPECL=$PHP_MCRYPTPECL"
    echo "PHPMVER=$PHPMVER"
    echo "PHPMUVER=$PHPMUVER"
    if [ -f /usr/local/src/centminmod/addons/php80-mcrypt.sh ]; then
        /usr/local/src/centminmod/addons/php80-mcrypt.sh menu
    fi
elif [[ "$PHP_MCRYPTPECL" = [yY] ]] && [[ "$PHPMUVER" = '7.4' ]]; then
    echo "PHP_MCRYPTPECL=$PHP_MCRYPTPECL"
    echo "PHPMVER=$PHPMVER"
    echo "PHPMUVER=$PHPMUVER"
    if [ -f /usr/local/src/centminmod/addons/php74-mcrypt.sh ]; then
        /usr/local/src/centminmod/addons/php74-mcrypt.sh menu
    fi
elif [[ "$PHP_MCRYPTPECL" = [yY] ]] && [[ "$PHPMUVER" = '7.3' ]]; then
    echo "PHP_MCRYPTPECL=$PHP_MCRYPTPECL"
    echo "PHPMVER=$PHPMVER"
    echo "PHPMUVER=$PHPMUVER"
    if [ -f /usr/local/src/centminmod/addons/php73-mcrypt.sh ]; then
        /usr/local/src/centminmod/addons/php73-mcrypt.sh menu
    fi
elif [[ "$PHP_MCRYPTPECL" = [yY] ]] && [[ "$PHPMUVER" = '7.2' ]]; then
    echo "PHP_MCRYPTPECL=$PHP_MCRYPTPECL"
    echo "PHPMVER=$PHPMVER"
    echo "PHPMUVER=$PHPMUVER"
    if [ -f /usr/local/src/centminmod/addons/php72-mcrypt.sh ]; then
        /usr/local/src/centminmod/addons/php72-mcrypt.sh menu
    fi
else
    echo "PHP_MCRYPTPECL=$PHP_MCRYPTPECL"
    echo "PHPMVER=$PHPMVER"
    echo "PHPMUVER=$PHPMUVER"
    if [[ -f "${CONFIGSCANDIR}/mcrypt.ini" ]]; then
        rm -rf "${CONFIGSCANDIR}/mcrypt.ini"
    fi
fi

# if [[ "$PHPSEVENTHREE_EXTFIX" != [nN] && "$PHPMUVER" = '7.3' && -f "${CONFIGSCANDIR}/mailparse.ini" ]]; then
#     cecho "PHP 7.3 detected removing incompatible ${CONFIGSCANDIR}/mailparse.ini" $boldyellow
#     cecho "rm -rf ${CONFIGSCANDIR}/mailparse.ini" $boldyellow
#     rm -rf "${CONFIGSCANDIR}/mailparse.ini"
# fi
if [[ "$PHPSEVENTHREE_EXTFIX" != [nN] && "$PHPMUVER" = '7.3' && -f "${CONFIGSCANDIR}/memcache.ini" ]]; then
    # cecho "PHP 7.3 detected removing incompatible ${CONFIGSCANDIR}/memcache.ini" $boldyellow
    # cecho "rm -rf ${CONFIGSCANDIR}/memcache.ini" $boldyellow
    # rm -rf "${CONFIGSCANDIR}/memcache.ini"
    echo
fi
# if [[ "$PHPSEVENTHREE_EXTFIX" != [nN] && "$PHPMUVER" = '7.3' && -f "${CONFIGSCANDIR}/memcached.ini" ]]; then
#     cecho "PHP 7.3 detected removing incompatible ${CONFIGSCANDIR}/memcached.ini" $boldyellow
#     cecho "rm -rf ${CONFIGSCANDIR}/memcached.ini" $boldyellow
#     rm -rf "${CONFIGSCANDIR}/memcached.ini"
# fi

fileinfo_standalone
phptimezonedb_install
php_ext_orphan_ini_disable
run_after_php_upgrade

# set php-fpm alias log inspection shotcuts
if [[ ! "$(grep fpm-errlog /root/.bashrc)" || ! "$(grep fpm-slowlog /root/.bashrc)" || ! "$(grep fpm-phperrlog /root/.bashrc)" ]]; then
  alias fpm-errlog='tail -10 /var/log/php-fpm/www-error.log'
  alias fpm-phperrlog='tail -10 /var/log/php-fpm/www-php.error.log'
  alias fpm-slowlog='tail -10 /var/log/php-fpm/www-slow.log'
  echo "alias fpm-errlog='tail -10 /var/log/php-fpm/www-error.log'" >> /root/.bashrc
  echo "alias fpm-phperrlog='tail -10 /var/log/php-fpm/www-php.error.log'" >> /root/.bashrc
  echo "alias fpm-slowlog='tail -10 /var/log/php-fpm/www-slow.log'" >> /root/.bashrc
fi
if [[ "$(id -u)" -ne '0' ]]; then
    # set php-fpm alias log inspection shotcuts
    if [[ ! "$(grep fpm-errlog $HOME/.bashrc)" || ! "$(grep fpm-slowlog $HOME/.bashrc)" || ! "$(grep fpm-phperrlog $HOME/.bashrc)" ]]; then
        alias fpm-errlog='tail -10 /var/log/php-fpm/www-error.log'
        alias fpm-phperrlog='tail -10 /var/log/php-fpm/www-php.error.log'
        alias fpm-slowlog='tail -10 /var/log/php-fpm/www-slow.log'
        echo "alias fpm-errlog='tail -10 /var/log/php-fpm/www-error.log'" >> $HOME/.bashrc
        echo "alias fpm-phperrlog='tail -10 /var/log/php-fpm/www-php.error.log'" >> $HOME/.bashrc
        echo "alias fpm-slowlog='tail -10 /var/log/php-fpm/www-slow.log'" >> $HOME/.bashrc
    fi
fi

echo
php --ini

echo
php -m
echo

# clean up /svr-setup downloads directory of older PHP source tarball/directories
find "$DIR_TMP" -maxdepth 1 \( -name 'php-5*' -o -name 'php-7*' -o -name 'php-8*' ! -name "php-${phpver}*" \)  -print
find "$DIR_TMP" -maxdepth 1 \( -name 'php-5*' -o -name 'php-7*' -o -name 'php-8*' ! -name "php-${phpver}*" \)  -exec rm -rf {} \;
find "$DIR_TMP" -maxdepth 1 \( -name 'libmemcached*' ! -name "libmemcached-${LIBMEMCACHED_VER}*" \)  -print
find "$DIR_TMP" -maxdepth 1 \( -name 'libmemcached*' ! -name "libmemcached-${LIBMEMCACHED_VER}*" \)  -exec rm -rf {} \;

# php upgrade logs older than 90 days will be gzip compressed to save space 
# & older logs than 120 days deleted
if [ -d "${CENTMINLOGDIR}" ]; then
    find "${CENTMINLOGDIR}" -type f -mtime +90 -name "*_php_upgrade.log" -exec gzip -9 {} \;
    find "${CENTMINLOGDIR}" -type f -mtime +120 -name "*_php_upgrade.log" -delete
fi

sar_call

# strip extensions before PHP-FPM restarts onto the new build: stripping after
# the restart left the running php-fpm mapping "(deleted)" pre-strip copies
strip_php_extensions

    if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ "$SWITCH_PHPFPM_SYSTEMD" = [yY] && -f "/usr/local/src/centminmod/tools/php-systemd.sh" && ! -f /usr/lib/systemd/system/php-fpm.service ]]; then
      /usr/local/src/centminmod/tools/php-systemd.sh fpm-systemd
        if [ ! -f /etc/systemd/system/php-fpm.service.d/failure-restart.conf ]; then
cat > "/etc/systemd/system/php-fpm.service.d/failure-restart.conf" <<TDG
[Unit]
StartLimitIntervalSec=30
StartLimitBurst=5

[Service]
Restart=on-failure
RestartSec=5s
TDG
        fi
    elif [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ "$SWITCH_PHPFPM_SYSTEMD" = [yY] && -f "/usr/local/src/centminmod/tools/php-systemd.sh" && ! -f /usr/lib/systemd/system/php-fpm.service ]]; then
      /usr/local/src/centminmod/tools/php-systemd.sh fpm-systemd
        if [ ! -f /etc/systemd/system/php-fpm.service.d/failure-restart.conf ] || [[ "$CENTOS_SEVEN" = '7' && "$(grep -o Unit /etc/systemd/system/php-fpm.service.d/failure-restart.conf)" = 'Unit' ]]; then
cat > "/etc/systemd/system/php-fpm.service.d/failure-restart.conf" <<TDG
[Service]
StartLimitInterval=30
StartLimitBurst=5
Restart=on-failure
RestartSec=5s
TDG
        fi
    fi
    # brotli CVE-2026-111497 stopgap: refresh or retire the php-fpm brotli
    # override so the restart below loads it, then confirm it after the restart
    if [ -f /usr/local/src/centminmod/tools/phpfpm-brotli.sh ]; then
      PHPFPM_BROTLI_SOURCE="$PHPFPM_BROTLI_SOURCE" bash /usr/local/src/centminmod/tools/phpfpm-brotli.sh prepare
    fi
    cmservice php-fpm restart
    if [ -f /usr/local/src/centminmod/tools/phpfpm-brotli.sh ]; then
      bash /usr/local/src/centminmod/tools/phpfpm-brotli.sh verify
    fi
    if [ -f /usr/bin/journalctl ]; then
        journalctl -xe -u php-fpm --no-pager | tail -20
    fi

phpiadmin

if [[ "$zendopcacheon" = [yY] && "$OLD_OPCACHEPHP" != [yY] ]]; then
    if [ -f "${CENTMINLOGDIR}/zendopcache_passfile.txt" ]; then
        cat "${CENTMINLOGDIR}/zendopcache_passfile.txt"
    fi
fi

# notes for users if PHP 7.0 detected
php-config --version | cut -d . -f1,2 | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
PHPSEVEN_CHECKVER=$?
echo "$PHPSEVEN_CHECKVER"

if [[ "$PHPSEVEN_CHECKVER" = '0' ]]; then
    cecho "***************************************************" $boldgreen
    cecho "PHP 7.0/7.1/7.2/7.3/7.4/8.0/8.1/8.2/8.3/8.4/8.5/8.6 detected.. remove unsupported PHP extensions manually" $boldyellow
    cecho "by removing their ini files listed below (if list is empty = nothing to do):" $boldyellow
    cecho "***************************************************" $boldgreen
    echo
    # if [ -f ${CONFIGSCANDIR}/igbinary.ini ]; then
    #     cecho "rm -rf ${CONFIGSCANDIR}/igbinary.ini" $boldyellow
    # fi
    # if [ -f ${CONFIGSCANDIR}/imagick.ini ]; then
    #     cecho "#rm -rf ${CONFIGSCANDIR}/imagick.ini" $boldyellow
    # fi
    # if [ -f ${CONFIGSCANDIR}/memcache.ini ]; then
    #     cecho "#rm -rf ${CONFIGSCANDIR}/memcache.ini" $boldyellow
    # fi
    if [ -f "${CONFIGSCANDIR}/mongodb.ini" ]; then
        cecho "rm -f ${CONFIGSCANDIR}/mongodb.ini" $boldyellow
    fi
    if [ -f "${CONFIGSCANDIR}/swoole.ini" ]; then
        cecho "rm -f ${CONFIGSCANDIR}/swoole.ini" $boldyellow
    fi
    # if [ -f ${CONFIGSCANDIR}/redis.ini ]; then
    #     cecho "#rm -f ${CONFIGSCANDIR}/redis.ini" $boldyellow
    # fi
    if [ -f "${CONFIGSCANDIR}/suhosin.ini" ]; then
        cecho "rm -f ${CONFIGSCANDIR}/suhosin.ini" $boldyellow
    fi
    # if [[ "$PHPMUVER" = '7.3' && -f "${CONFIGSCANDIR}/mailparse.ini" ]]; then
    #     cecho "PHP 7.3 detected removing incompatible ${CONFIGSCANDIR}/mailparse.ini" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/mailparse.ini" $boldyellow
    # fi
    # if [[ "$PHPMUVER" = '7.3' && -f "${CONFIGSCANDIR}/memcache.ini" ]]; then
    #     # cecho "PHP 7.3 detected removing incompatible ${CONFIGSCANDIR}/memcache.ini" $boldyellow
    #     # cecho "rm -f ${CONFIGSCANDIR}/memcache.ini" $boldyellow
    #     echo
    # fi
    # if [[ "$PHPMUVER" = '7.3' && -f "${CONFIGSCANDIR}/memcached.ini" ]]; then
    #     cecho "PHP 7.3 detected removing incompatible ${CONFIGSCANDIR}/memcached.ini" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/memcached.ini" $boldyellow
    # fi
    # if [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' ]] && [ -f "${CONFIGSCANDIR}/mcrypt.ini" ]; then
    #     cecho "PHP 8.0 detected removing incompatible ${CONFIGSCANDIR}/mcrypt.ini" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/mcrypt.ini" $boldyellow
    #     rm -f ${CONFIGSCANDIR}/mcrypt.ini
    #     echo
    # fi
    # if [[ "$PHPMUVER" = '8.1' || "$PHPVER_ID" -ge '80100' ]] && [ -f "${CONFIGSCANDIR}/geoip.ini" ]; then
    #     cecho "PHP 8.1 detected removing incompatible ${CONFIGSCANDIR}/geoip.ini" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/geoip.ini" $boldyellow
    #     echo
    # fi
    # if [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' ]] && [ -f "${CONFIGSCANDIR}/imagick.ini" ]; then
    #     cecho "PHP 8.0 detected removing incompatible ${CONFIGSCANDIR}/imagick.ini" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/imagick.ini" $boldyellow
    #     echo
    # fi
    # if [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' ]] && [ -f "${CONFIGSCANDIR}/memcache.ini" ]; then
    #     cecho "PHP 8.0 detected removing incompatible ${CONFIGSCANDIR}/memcache.ini" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/memcache.ini" $boldyellow
    #     echo
    # fi
    # if [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' || "$PHPMUVER" = 'NGDEBUG' ]] && [ -f "${CONFIGSCANDIR}/igbinary.ini" ]; then
    #     # disable igbinary on PHP 8.0+ due to segfaulting
    #     cecho "PHP 8.0 detected removing incompatible ${CONFIGSCANDIR}/igbinary.ini due to segfaults" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/igbinary.ini" $boldyellow
    #     rm -f ${CONFIGSCANDIR}/igbinary.ini
    #     echo
    # fi
    # if [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' || "$PHPMUVER" = 'NGDEBUG' ]] && [ -f "${CONFIGSCANDIR}/redis.ini" ]; then
    #     # disable redis on PHP 8.0+ due to segfaulting
    #     cecho "PHP 8.0 detected removing incompatible ${CONFIGSCANDIR}/redis.ini" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/redis.ini" $boldyellow
    #     rm -f ${CONFIGSCANDIR}/redis.ini
    #     echo
    # fi
    echo
    cecho "then restart PHP-FPM again..." $boldyellow
    echo
fi
php86_upgrade_notice post
# timezonedb php extension not compatible with PHP 5.6
if [[ "$PHPMUVER" = '5.6' && -f "${CONFIGSCANDIR}/timezonedb.ini" ]]; then
    check_timezonedb_installed=$(php -m 2>&1 | grep -v 'Unable to load dynamic library' | grep -o timezonedb)
    if [[ "$check_timezonedb_installed" != 'timezonedb' ]]; then
        rm -f "${CONFIGSCANDIR}/timezonedb.ini"
        cmservice php-fpm restart >/dev/null 2>&1
    fi
fi
    if [[ "$PHP_SECURED" = [yY] ]]; then
        echo "***************************************************"
        checksec_phpext
        echo "***************************************************"
        echo "checksec --format=json --file=/usr/local/sbin/php-fpm --extended 2>/dev/null | jq -r"
        checksec --format=json --file=/usr/local/sbin/php-fpm --extended 2>/dev/null | jq -r
    fi
    if [[ "$PHP_LDMOLD" = [yY] ]]; then
        echo
        echo "***************************************************"
        echo "readelf -p .comment $(which php)"
        readelf -p .comment $(which php)
        echo
    fi
    echo "***************************************************"
    # remove cached PHP latest version file
    rm -f /var/cache/centminmod/version-check/php_version_cache
    php-config
    echo "***************************************************"
    php -v
    echo "***************************************************"
    if [ "$CPU_MARCH" ]; then
        cecho "* PHP compiled with CPU_MARCH=$CPU_MARCH" $boldgreen
    fi
    cecho "* PHP upgraded and auto reinstalled PHP extensions" $boldgreen

    # CentOS 7 + Custom OpenSSL Configuration Verification
    if [[ "$CENTOS_SEVEN" -eq '7' && "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
        echo "***************************************************"
        cecho "* CentOS 7 + Custom OpenSSL Configuration Detected" $boldyellow
        echo "***************************************************"

        # Verify LDAP extension is disabled
        if php -m 2>&1 | grep -q "^ldap$"; then
            cecho "  ✗ WARNING: LDAP extension is enabled (should be disabled)" $boldred
        else
            cecho "  ✓ LDAP extension disabled (prevents OpenSSL 1.0.2 conflicts)" $boldgreen
        fi

        # Verify SNMP extension is disabled
        if php -m 2>&1 | grep -q "^snmp$"; then
            cecho "  ✗ WARNING: SNMP extension is enabled (should be disabled)" $boldred
        else
            cecho "  ✓ SNMP extension disabled (prevents OpenSSL 1.0.2 conflicts)" $boldgreen
        fi

        # Verify custom OpenSSL linkage
        if ldd /usr/local/bin/php 2>/dev/null | grep -q "/opt/openssl/lib.*libssl.so.1.1"; then
            cecho "  ✓ Custom OpenSSL 1.1.1w linked successfully" $boldgreen
        else
            cecho "  ✗ WARNING: Custom OpenSSL not detected in PHP binary" $boldred
        fi

        # Verify NO system OpenSSL 1.0.2 linkage
        if ldd /usr/local/bin/php 2>/dev/null | grep -q "libssl.so.10"; then
            cecho "  ✗ ERROR: System OpenSSL 1.0.2 detected (symbol conflicts possible!)" $boldred
        else
            cecho "  ✓ No OpenSSL 1.0.2 conflicts detected" $boldgreen
        fi

        # Verify libzip compiled with custom OpenSSL
        if [ -f /usr/local/lib64/libzip.so ]; then
            if ldd /usr/local/lib64/libzip.so 2>/dev/null | grep -q "/opt/openssl/lib64/libcrypto.so.1.1"; then
                cecho "  ✓ libzip compiled with custom OpenSSL 1.1.1w" $boldgreen
            elif ldd /usr/local/lib64/libzip.so 2>/dev/null | grep -q "libcrypto.so.10"; then
                cecho "  ✗ WARNING: libzip using system OpenSSL 1.0.2 (rebuild required)" $boldred
            else
                cecho "  ⚠ libzip OpenSSL linkage unclear" $boldyellow
            fi
        fi

        # Verify no ICU version conflicts
        if ldd /usr/local/bin/php 2>/dev/null | grep -q "libicuuc.so.50"; then
            cecho "  ✗ WARNING: PHP using old ICU 50 (system version)" $boldred
        elif ldd /usr/local/bin/php 2>/dev/null | grep -q "libicuuc.so.62"; then
            # Check if custom cURL has libpsl pulling in ICU 50
            if [ -f /opt/curl_php/lib/libcurl.so ] && ldd /opt/curl_php/lib/libcurl.so 2>/dev/null | grep -q "libpsl"; then
                cecho "  ✗ WARNING: cURL libpsl detected (may cause ICU conflicts)" $boldred
            else
                cecho "  ✓ ICU 62 in use, no version conflicts detected" $boldgreen
            fi
        fi

        # Verify custom uw-imap if IMAP enabled
        if php -m 2>&1 | grep -q "^imap$"; then
            if php -i 2>/dev/null | grep -q "IMAP c-Client.*2007f"; then
                cecho "  ✓ Custom uw-imap 2007f compiled with OpenSSL 1.1.1w" $boldgreen
            fi
        fi

        # Summary
        echo "***************************************************"
        cecho "  Configuration: PHP_CUSTOMSSL_FORCE='y'" $boldyellow
        cecho "  OpenSSL Path: /opt/openssl" $boldyellow
        cecho "  cURL Path: /opt/curl_php" $boldyellow
        if [ -d /opt/uw-imap ]; then
            cecho "  uw-imap Path: /opt/uw-imap" $boldyellow
        fi
        echo "***************************************************"
    fi

    if [[ "$PHP_PGO" = [yY] ]] && [[ "$PHPMUVER" = '7.0' || "$PHPMUVER" = '7.1' || "$PHPMUVER" = '7.2' || "$PHPMUVER" = '7.3' || "$PHPMUVER" = '7.4' || "$PHPMUVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPVER_ID" -ge '80000' ]]; then
        cecho "* PHP_PGO='y' detected. PHP compiled with Profile Guided Optimizations" $boldgreen
        cecho "* https://software.intel.com/en-us/blogs/2015/10/09/pgo-let-it-go-php" $boldgreen
    fi
    echo "***************************************************"

    # if you set /etc/centminmod/custom_config.inc file to
    # PHP_UPDATEMAINTENANCE=y
    # then whenever you run php upgrade, you put all sites
    # on server into 503 maintenance mode first and once
    # updated, disable 503 maintenance mod after
    if [[ "$PHP_UPDATEMAINTENANCE" = [yY] ]]; then
        if [ -f /usr/bin/sitestatus ]; then
            /usr/bin/sitestatus on
        fi
    fi

    # stop yum/dnf updates removing a library soname from under this build
    if [[ "$PHP_LIBS_VERSIONLOCK" = [yY] && -f "${SCRIPT_DIR}/tools/php-libs-versionlock.sh" ]]; then
        bash "${SCRIPT_DIR}/tools/php-libs-versionlock.sh" lock
        php_libs_update_warn
    fi

    # brotli CVE-2026-111497 stopgap: show what php-fpm loads while the
    # tools/phpfpm-brotli.sh override is in effect
    if [ -f /etc/systemd/system/php-fpm.service.d/brotli-source.conf ]; then
        echo "***************************************************"
        echo "${SCRIPT_DIR}/tools/phpfpm-brotli.sh status"
        bash "${SCRIPT_DIR}/tools/phpfpm-brotli.sh" status
        echo
        echo "systemctl show -p Environment php-fpm"
        systemctl show -p Environment php-fpm
        echo
        echo "/opt/brotli_php/current/bin/brotli -V"
        /opt/brotli_php/current/bin/brotli -V
    fi

    if [ -f "$(which figlet)" ]; then
        figlet -ckf standard "PHP Upgraded"
    fi

  fi

# error check
################

}