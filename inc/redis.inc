redis_server_install() {
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$REDIS_SERVER_INSTALL" = [yY] ]]; then
    {
    pushd "${SCRIPT_DIR}/addons/"
    # echo "Download to ${SCRIPT_DIR}/addons/redis-server-install.sh"
    # wget -4 https://github.com/centminmod/centminmod-redis/raw/master/redis-install.sh -O ${SCRIPT_DIR}/addons/redis-server-install.sh
    # chmod +x redis-server-install.sh
    if [ -f "${SCRIPT_DIR}/addons/redis-server-install.sh" ]; then
      echo "Run redis installer ${SCRIPT_DIR}/addons/redis-server-install.sh"
      ${SCRIPT_DIR}/addons/redis-server-install.sh install
      echo
      echo "Redis Info"
      redis-cli info server
      echo
    else
      echo
      echo "error: ${SCRIPT_DIR}/addons/redis-server-install.sh not found"
      echo
    fi
    popd
    } 2>&1 | tee -a "${CENTMINLOGDIR}/redis-server-install_${DT}.log"
  fi
}

checkredis_server_install() {
  # if redis-cli not installed, install it
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$REDIS_SERVER_INSTALL" = [yY] ]] && [[ ! -f /usr/bin/redis-cli ]]; then
    echo "*************************************************"
    cecho "* Installing redis server" $boldgreen
    echo "*************************************************"
    echo "detected centmin.sh menu option 13 run"
    echo "assumes you want to use redis PHP extension"
    echo "but redis server isn't installed"
    echo
    echo "installing redis server..."
    echo
    redis_server_install
    echo
  fi
}

#######################################################
checkredistar() {

  if [[ "$REDIS_PHPCURRENTVER" = '8.6' || "$PHPMUVER" = '8.6' || "$REDIS_PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.5' || "$REDIS_PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.4' || "$REDIS_PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.3' || "$REDIS_PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.2' || "$REDIS_PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.1' || "$REDIS_PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '7.1' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '7.0' ]]; then
    if [[ "$REDISPHP_GIT" != [yY] ]]; then
      # PHP 7.4+ (including 8.0-8.6) uses Redis PHP 6.3.0
      if [[ "$REDIS_PHPCURRENTVER" = '8.6' || "$PHPMUVER" = '8.6' || "$REDIS_PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.5' || "$REDIS_PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.4' || "$REDIS_PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.3' || "$REDIS_PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.2' || "$REDIS_PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.1' || "$REDIS_PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.0' || "$REDIS_PHPCURRENTVER" = '7.4' || "$PHPMUVER" = '7.4' ]]; then
        REDISPHP_VER="$REDISPHPSEVENFOUR_VER"
        echo "checkredistar: REDISPHP_VER=$REDISPHP_VER"
      # PHP 7.2-7.3 uses Redis PHP 6.0.2
      elif [[ "$REDIS_PHPCURRENTVER" = '7.3' || "$PHPMUVER" = '7.3' || "$REDIS_PHPCURRENTVER" = '7.2' || "$PHPMUVER" = '7.2' ]]; then
        REDISPHP_VER="$REDISPHPSEVENTWO_VER"
        echo "checkredistar: REDISPHP_VER=$REDISPHP_VER"
      # INITIALINSTALL path for PHP 7.4+
      elif [[ "$INITIALINSTALL" = [yY] ]] && [[ "$PHPMVER" = '8.6' || "$PHPMVER" = '8.5' || "$PHPMVER" = '8.4' || "$PHPMVER" = '8.3' || "$PHPMVER" = '8.2' || "$PHPMVER" = '8.1' || "$PHPMVER" = '8.0' || "$PHPMVER" = '7.4' ]]; then
        REDISPHP_VER="$REDISPHPSEVENFOUR_VER"
        echo "checkredistar: REDISPHP_VER=$REDISPHP_VER"
      # INITIALINSTALL path for PHP 7.2-7.3
      elif [[ "$INITIALINSTALL" = [yY] ]] && [[ "$PHPMVER" = '7.3' || "$PHPMVER" = '7.2' ]]; then
        REDISPHP_VER="$REDISPHPSEVENTWO_VER"
        echo "checkredistar: REDISPHP_VER=$REDISPHP_VER"
      else
        # PHP 7.0-7.1 fallback
        REDISPHP_VER="$REDISPHPSEVEN_VER"
        echo "checkredistar: REDISPHP_VER=$REDISPHP_VER"
      fi
      PHPEXT_REDISLINKFILE="phpredis-${REDISPHP_VER}.tgz"
      PHPEXT_REDISLINK="https://github.com/phpredis/phpredis/archive/${REDISPHP_VER}.tar.gz"
      PHPEXT_REDISLINKGITLAB="https://gitlab.com/centminmod-github-mirror/phpredis/repository/archive.tar.gz?ref=${REDISPHP_VER}"
      PHPEXT_REDISLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/redis/${PHPEXT_REDISLINKFILE}"
    fi
  fi

cecho "Check if ${PHPEXT_REDISLINKFILE} exists" $boldyellow
if [ ! -f "${DIR_TMP}/${PHPEXT_REDISLINKFILE}" ]; then
  cecho "Downloading redis PHP extension.." $boldgreen
  redisphptarball || return $?
elif [[ -f "${DIR_TMP}/${PHPEXT_REDISLINKFILE}" && ! -d "${DIR_TMP}/phpredis-${REDISPHP_VER}" ]]; then
  pushd "$DIR_TMP"
  tar xzf "${PHPEXT_REDISLINKFILE}" || return $?
  popd
fi

}

phpredis_igbinary_validate() {
    if [[ "$PHPREDIS_IGBINARY" = [yY] && "$IGBINARY_INSTALL" != [yY] ]]; then
        echo "PHPREDIS_IGBINARY=y requires IGBINARY_INSTALL=y"
        return 1
    fi
    return 0
}

phpredis_igbinary_available() {
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" -r 'exit(extension_loaded("igbinary") && class_exists("Redis", false) && defined("Redis::SERIALIZER_IGBINARY") && (new Redis)->setOption(Redis::OPT_SERIALIZER, Redis::SERIALIZER_IGBINARY) ? 0 : 1);'
}

checkigbinary() {
    [[ "$IGBINARY_INSTALL" = [yY] ]] || return 0
    PHPEXTDIRD=$(php_extension_dir)
    cecho "Checking for igbinary.so ..." $boldgreen
    cecho "Check if ${PHPEXTDIRD}/igbinary.so or ${CONFIGSCANDIR}/igbinary.ini exists" $boldyellow

    if [[ ! -f ${CONFIGSCANDIR}/igbinary.ini || ! -f "${PHPEXTDIRD}/igbinary.so" ]]; then
     funct_igbinaryinstall || return $?
     #echo "will need to reinstall memcached extensions if needed"
     return 0
    fi
    
    # check for different igbinary versions
    if [ -f "${CMM_PHP_PREFIX:-/usr/local}/bin/php" ]; then
        if ! "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri igbinary >/dev/null 2>&1 || { [[ "$IGBINARYGIT" != [yY] ]] && [[ "$("${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri igbinary | awk '/igbinary version/ {print $4}')" != "${IGBINARY_VERSION}" ]]; }; then
            cecho "Check for different igbinary versions ..." $boldgreen
            funct_igbinaryinstall || return $?
        fi
    fi
}

#######################################################
redisinstall() {
    if [[ "$PHP_INSTALL" = [yY] ]]; then
    phpredis_igbinary_validate || return $?

    REDIS_SUBMENU=$1

    if [[ "$REDIS_SUBMENU" = 'submenu' ]]; then
        REDIS_PHPCURRENTVER=$(php-config --version | cut -d . -f1,2)
    fi

    PHPEXTDIRD=$(php_extension_dir)

    echo "*************************************************"
    cecho "* Installing redis PHP extension" $boldgreen
    echo "*************************************************"
    echo "Downloading redis PHP extension..."
    cd $DIR_TMP || return $?
      # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return 1
if [[ "$INITIALINSTALL" != [yY] || "$PHPREDIS_IGBINARY" = [yY] ]]; then
    checkigbinary || return $?
fi

# phpredis 6.3.0, the newest release, fails to build on PHP 8.6 (INI_INT/INI_STR
# removed) and only the develop branch builds. Check the installed PHP so fresh
# installs are covered too: PHPMUVER and REDIS_PHPCURRENTVER are unset there.
local redis_php_vernum
redis_php_vernum=$("${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --vernum 2>/dev/null)
[[ "$redis_php_vernum" =~ ^[0-9]+$ ]] || redis_php_vernum="${PHPVER_ID:-0}"
if [[ "$redis_php_vernum" -ge 80600 ]]; then
    if [[ "$PHPREDIS_STABLE" = [yY] ]]; then
        cecho "PHPREDIS_STABLE=y ignored: no phpredis release builds on PHP 8.6 yet, using the develop branch" $boldyellow
    fi
    REDISPHP_GIT='y'
# Menu 5 can force Git before reaching the installer; honor the explicit release choice.
elif [[ "$PHPREDIS_STABLE" = [yY] ]]; then
    REDISPHP_GIT='n'
fi
# a PHP slot's git build needs no release tarball (its build dir starts empty every time)
[[ -n "${CMM_PHP_SLOT:-}" && "$REDISPHP_GIT" = [yY] ]] || checkredistar || return $?

echo
echo "redisinstall: PHPVER_ID=$PHPVER_ID"
echo "redisinstall: REDIS_PHPCURRENTVER=$REDIS_PHPCURRENTVER"
echo "redisinstall: PHPMUVER=$PHPMUVER"
echo "redisinstall: REDIS_PHPCURRENTVER=$REDIS_PHPCURRENTVER"
echo

if [[ "$REDIS_PHPCURRENTVER" = '8.6' || "$PHPMUVER" = '8.6' || "$REDIS_PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.5' || "$REDIS_PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.4' || "$REDIS_PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.3' || "$REDIS_PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.2' || "$REDIS_PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.1' || "$REDIS_PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$REDIS_PHPCURRENTVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '7.1' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '7.0' ]]; then
    if [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ "$REDIS_PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.0' || "$REDIS_PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.1' || "$REDIS_PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.2' || "$REDIS_PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.3' ]]; then
        [[ "$PHPREDIS_STABLE" = [yY] ]] || REDISPHP_GIT='y'
        AUTODETECPHP_OVERRIDE='y'
    fi

    # PHP 8.6: phpredis 6.3.0 fails to build (INI_INT/INI_STR removed), develop builds
    if [[ "$REDIS_PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.4' || "$REDIS_PHPCURRENTVER" = '8.6' || "$PHPMUVER" = '8.6' ]]; then
        [[ "$PHPREDIS_STABLE" = [yY] ]] || REDISPHP_GIT='y'
        AUTODETECPHP_OVERRIDE='y'
    fi

    # banner printed after the REDISPHP_GIT dispatch is decided - on the git
    # path REDISPHP_VER is not used and may hold a stale default
    if [[ "$REDISPHP_GIT" = [yY] ]]; then
        cecho "Compiling PHP redis extension from phpredis develop branch for PHP ..." $boldgreen
    else
        cecho "Compiling PHP redis-${REDISPHP_VER} extension for PHP ..." $boldgreen
    fi

    pwd
    echo "cd $DIR_TMP"
    cd $DIR_TMP || return $?
    if [[ "$REDISPHP_GIT" = [yY] ]]; then
        rm -rf redis-develop
    
        PHPREDISGITLINK='https://github.com/phpredis/phpredis'
        # fallback mirror if official github is down, use gitlab mirror
        curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 $PHPREDISGITLINK | grep -qE '^HTTP/.* 200'
        PHPREDISGITCURLCHECK=$?
        if [[ "$PHPREDISGITCURLCHECK" != '0' ]]; then
            PHPREDISGITLINK='https://gitlab.com/centminmod-github-mirror/phpredis.git'
        fi
        if [ ! -d redis-develop ]; then
            time git clone -b develop "$PHPREDISGITLINK" redis-develop || return $?
            git -C redis-develop submodule update --init || return $?
        fi
        cd redis-develop || return $?
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        if [[ "$CENTOS_SIX" -eq '6' ]]; then
            # PHP 7.3.0 + centos 6 issue https://community.centminmod.com/posts/69561/
            if [ ! -f /usr/bin/autoconf268 ]; then
                echo "yum -q -y install autoconf268"
                yum -q -y install autoconf268 || return $?
            fi
            if [ -f /usr/bin/autoconf268 ]; then
                export PHP_AUTOCONF=/usr/bin/autoconf268
                export PHP_AUTOHEADER=/usr/bin/autoheader268
            fi
        fi
        "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || return $?
        redis_check_zstd=$(grep -o 'enable-redis-zstd' config.m4)
        # a PHP slot build installs no packages and builds without a compression library it lacks
        if [[ "$redis_check_zstd" = 'enable-redis-zstd' && -n "${CMM_PHP_SLOT:-}" && ! "$(rpm -qa libzstd-devel)" ]]; then
            echo "PHP slot $CMM_PHP_SLOT: building redis without zstd support: libzstd-devel is not installed"
            redis_check_zstd=''
        fi
        if [[ "$redis_check_zstd" = 'enable-redis-zstd' ]]; then
            if [[ ! "$(rpm -qa libzstd-devel)" ]]; then
                yum -q -y install libzstd libzstd-devel || return $?
            fi
            redis_zstd_opt=' --enable-redis-zstd'
        else
            redis_zstd_opt=''
        fi
        redis_check_lz4=$(grep -o 'enable-redis-lz4' config.m4)
        if [[ "$redis_check_lz4" = 'enable-redis-lz4' && -n "${CMM_PHP_SLOT:-}" && ! "$(rpm -qa lz4-devel)" ]]; then
            echo "PHP slot $CMM_PHP_SLOT: building redis without lz4 support: lz4-devel is not installed"
            redis_check_lz4=''
        fi
        if [[ "$redis_check_lz4" = 'enable-redis-lz4' ]]; then
            if [[ ! "$(rpm -qa lz4-devel)" ]]; then
                yum -q -y install lz4 lz4-devel || return $?
            fi
            redis_lzfour_opt=' --enable-redis-lz4 --with-liblz4'
        else
            redis_lzfour_opt=''
        fi
        redis_check_lzf=$(grep -o 'enable-redis-lzf' config.m4)
        if [[ "$redis_check_lzf" = 'enable-redis-lzf' && -z "${CMM_PHP_SLOT:-}" ]]; then
            if [[ ! "$(rpm -qa liblzf)" ]]; then
                yum -q -y install liblzf liblzf-devel || return $?
            fi
            # redis_lzf_opt=' --enable-redis-lzf'
            redis_lzf_opt=''
        else
            redis_lzf_opt=''
        fi
        if [[ -f "${PHPEXTDIRD}/igbinary.so" ]] && [ "$IGBINARY_INSTALL" == 'y' ]; then
            if [[ "$PHPREDIS_IGBINARY" != [yY] ]] && [[ "$("${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --vernum 2>/dev/null)" -ge 70400 || "$PHPMUVER" = 'NGDEBUG' ]]; then
                # Keep modern igbinary integration opt-in until tested on the target stack.
                echo "redis php configure"
                echo "CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=${CMM_PHP_CONFIG:-/usr/local/bin/php-config}${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt}"
                CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}"${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt} || return $?
            else
                echo "redis php configure"
                echo "CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=${CMM_PHP_CONFIG:-/usr/local/bin/php-config} --enable-redis-igbinary${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt}"
                CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --enable-redis-igbinary${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt} || return $?
            fi
        else
            echo "redis php configure"
            echo "CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=${CMM_PHP_CONFIG:-/usr/local/bin/php-config}${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt}"
            CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}"${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt} || return $?
        fi
        make${MAKETHREADS} || return $?
        make install || return $?
    else
        # PHP 7.4+ (including 8.0-8.6) uses Redis PHP 6.3.0
        if [[ "$REDIS_PHPCURRENTVER" = '8.6' || "$PHPMUVER" = '8.6' || "$REDIS_PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.5' || "$REDIS_PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.4' || "$REDIS_PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.3' || "$REDIS_PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.2' || "$REDIS_PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.1' || "$REDIS_PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.0' || "$REDIS_PHPCURRENTVER" = '7.4' || "$PHPMUVER" = '7.4' ]]; then
            REDISPHP_VER="$REDISPHPSEVENFOUR_VER"
            echo "REDISPHP_GIT=n: REDISPHP_VER=$REDISPHP_VER"
        # PHP 7.2-7.3 uses Redis PHP 6.0.2
        elif [[ "$REDIS_PHPCURRENTVER" = '7.3' || "$PHPMUVER" = '7.3' || "$REDIS_PHPCURRENTVER" = '7.2' || "$PHPMUVER" = '7.2' ]]; then
            REDISPHP_VER="$REDISPHPSEVENTWO_VER"
            echo "REDISPHP_GIT=n: REDISPHP_VER=$REDISPHP_VER"
        # INITIALINSTALL path for PHP 7.4+
        elif [[ "$INITIALINSTALL" = [yY] ]] && [[ "$PHPMVER" = '8.6' || "$PHPMVER" = '8.5' || "$PHPMVER" = '8.4' || "$PHPMVER" = '8.3' || "$PHPMVER" = '8.2' || "$PHPMVER" = '8.1' || "$PHPMVER" = '8.0' || "$PHPMVER" = '7.4' ]]; then
            REDISPHP_VER="$REDISPHPSEVENFOUR_VER"
            echo "REDISPHP_GIT=n: REDISPHP_VER=$REDISPHP_VER"
        # INITIALINSTALL path for PHP 7.2-7.3
        elif [[ "$INITIALINSTALL" = [yY] ]] && [[ "$PHPMVER" = '7.3' || "$PHPMVER" = '7.2' ]]; then
            REDISPHP_VER="$REDISPHPSEVENTWO_VER"
            echo "REDISPHP_GIT=n: REDISPHP_VER=$REDISPHP_VER"
        else
            # PHP 7.0-7.1 fallback
            REDISPHP_VER="$REDISPHPSEVEN_VER"
            echo "REDISPHP_GIT=n: REDISPHP_VER=$REDISPHP_VER"
        fi
        if [[ "$PHP_PIE_INSTALL" = [yY] ]]; then
            # same zstd/lz4 support as the tarball build; lzf stays off;
            # --with-liblz4 needs a value under PIE, =yes equals the bare flag
            local redis_pie_opts='--enable-redis-zstd --enable-redis-lz4 --with-liblz4=yes'
            if [[ ! "$(rpm -qa libzstd-devel)" ]]; then
                yum -q -y install libzstd libzstd-devel || return $?
            fi
            if [[ ! "$(rpm -qa lz4-devel)" ]]; then
                yum -q -y install lz4 lz4-devel || return $?
            fi
            if [[ -f "${PHPEXTDIRD}/igbinary.so" && "$IGBINARY_INSTALL" == 'y' && "$PHPREDIS_IGBINARY" = [yY] ]]; then
                redis_pie_opts="${redis_pie_opts} --enable-redis-igbinary"
            fi
        fi
        if [[ "$PHP_PIE_INSTALL" = [yY] ]] && php_pie_install redis "phpredis/phpredis:${REDISPHP_VER}" \
            "CFLAGS=${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" "CPPFLAGS=-D_FORTIFY_SOURCE=2" "CXXFLAGS=-fPIC -O2" "LDFLAGS=-Wl,-z,relro,-z,now -pie" -- $redis_pie_opts; then
            :
        else
        pwd
        echo "cd $DIR_TMP"
        cd $DIR_TMP || return $?
        #tar xvzf ${PHPEXT_REDISLINKFILE}
        cd ${DIR_TMP}/phpredis-${REDISPHP_VER} || return $?
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || return $?
        redis_check_zstd=$(grep -o 'enable-redis-zstd' config.m4)
        # a PHP slot build installs no packages and builds without a compression library it lacks
        if [[ "$redis_check_zstd" = 'enable-redis-zstd' && -n "${CMM_PHP_SLOT:-}" && ! "$(rpm -qa libzstd-devel)" ]]; then
            echo "PHP slot $CMM_PHP_SLOT: building redis without zstd support: libzstd-devel is not installed"
            redis_check_zstd=''
        fi
        if [[ "$redis_check_zstd" = 'enable-redis-zstd' ]]; then
            if [[ ! "$(rpm -qa libzstd-devel)" ]]; then
                yum -q -y install libzstd libzstd-devel || return $?
            fi
            redis_zstd_opt=' --enable-redis-zstd'
        else
            redis_zstd_opt=''
        fi
        redis_check_lz4=$(grep -o 'enable-redis-lz4' config.m4)
        if [[ "$redis_check_lz4" = 'enable-redis-lz4' && -n "${CMM_PHP_SLOT:-}" && ! "$(rpm -qa lz4-devel)" ]]; then
            echo "PHP slot $CMM_PHP_SLOT: building redis without lz4 support: lz4-devel is not installed"
            redis_check_lz4=''
        fi
        if [[ "$redis_check_lz4" = 'enable-redis-lz4' ]]; then
            if [[ ! "$(rpm -qa lz4-devel)" ]]; then
                yum -q -y install lz4 lz4-devel || return $?
            fi
            redis_lzfour_opt=' --enable-redis-lz4 --with-liblz4'
        else
            redis_lzfour_opt=''
        fi
        redis_check_lzf=$(grep -o 'enable-redis-lzf' config.m4)
        if [[ "$redis_check_lzf" = 'enable-redis-lzf' && -z "${CMM_PHP_SLOT:-}" ]]; then
            if [[ ! "$(rpm -qa liblzf)" ]]; then
                yum -q -y install liblzf liblzf-devel || return $?
            fi
            # redis_lzf_opt=' --enable-redis-lzf'
            redis_lzf_opt=''
        else
            redis_lzf_opt=''
        fi
        if [[ -f "${PHPEXTDIRD}/igbinary.so" ]] && [ "$IGBINARY_INSTALL" == 'y' ]; then
            if [[ "$PHPMUVER" = '5.5' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '5.5' ]]; then
                echo "php configure alt"
                echo "CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=${CMM_PHP_CONFIG:-/usr/local/bin/php-config}"
                CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || return $?
            else
                if [[ "$PHPREDIS_IGBINARY" != [yY] ]] && [[ "$("${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --vernum 2>/dev/null)" -ge 70400 || "$PHPMUVER" = 'NGDEBUG' ]]; then
                    # Keep modern igbinary integration opt-in until tested on the target stack.
                    echo "redis php configure alt"
                    echo "CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=${CMM_PHP_CONFIG:-/usr/local/bin/php-config}${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt}"
                    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}"${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt} || return $?
                else
                    echo "redis php configure alt"
                    echo "CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=${CMM_PHP_CONFIG:-/usr/local/bin/php-config} --enable-redis-igbinary${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt}"
                    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --enable-redis-igbinary${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt} || return $?
                fi
            fi
        else
            echo "php configure alt"
            echo "CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=${CMM_PHP_CONFIG:-/usr/local/bin/php-config}${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt}"
            CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}"${redis_zstd_opt}${redis_lzfour_opt}${redis_lzf_opt} || return $?
        fi
        make${MAKETHREADS} || return $?
        make install || return $?
        fi
    fi
else
    cecho "Compiling PHP redis-${REDISPHP_VER} extension..." $boldgreen

    pwd
    echo "cd $DIR_TMP"
    cd $DIR_TMP || return $?
    #tar xvzf ${PHPEXT_REDISLINKFILE}
    cd ${DIR_TMP}/phpredis-${REDISPHP_VER} || return $?
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        make clean
    fi
    "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || return $?
    if [[ -f "${PHPEXTDIRD}/igbinary.so" ]] && [ "$IGBINARY_INSTALL" == 'y' ]; then
        if [[ "$PHPMUVER" = '5.5' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '5.5' ]]; then
            CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || return $?
        else
            CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --enable-redis-igbinary || return $?
        fi
    else
        CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || return $?
    fi
    make${MAKETHREADS} || return $?
    make install || return $?
fi # php 7 or not

#######################################################
# check to see if redis.so already loaded in php.ini

REDISSOCHECK=`grep 'redis.so' "${CMM_PHP_INI:-/usr/local/lib/php.ini}"`
REDISSOCHECKB=$(grep 'redis.so' ${CONFIGSCANDIR}/redis.ini)
PHPEXTDIRD=$(php_extension_dir)
if [[ -n "${CMM_PHP_SLOT:-}" && ! -s "${PHPEXTDIRD}/redis.so" ]]; then
    echo "PHP slot $CMM_PHP_SLOT: redis.so is not in ${PHPEXTDIRD}"
    return 1
fi

if [[ -z "$REDISSOCHECK" || -z "$REDISSOCHECKB" ]]; then
    #echo "" >> /usr/local/lib/php.ini
    echo "extension=redis.so" > "${CONFIGSCANDIR}/redis.ini" || return $?
else
    echo ""
    echo "redis.so already loaded in ${CONFIGSCANDIR}/redis.ini"
    echo "$REDISSOCHECK"
    echo ""
fi # redis.so check

    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri redis >/dev/null || return $?

    # if [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' || "$PHPMUVER" = 'NGDEBUG' ]] && [ -f "${CONFIGSCANDIR}/redis.ini" ]; then
    #     # disable redis on PHP 8.0+ due to segfaulting
    #     cecho "PHP 8.0 detected removing incompatible ${CONFIGSCANDIR}/redis.ini" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/redis.ini" $boldyellow
    #     rm -f ${CONFIGSCANDIR}/redis.ini
    #     echo
    # fi
    if [[ "$PHPREDIS_IGBINARY" = [yY] ]]; then
        phpredis_igbinary_available || { echo "PhpRedis igbinary support is unavailable after installation"; return 1; }
    fi
    if [[ "$REDIS_SUBMENU" = 'submenu' ]]; then
        "${CMM_PHP_PREFIX:-/usr/local}/sbin/php-fpm" -t ${CMM_PHPFPM_CONF:+-y "$CMM_PHPFPM_CONF"} || return $?
        php_fpm_apply restart || return $?
    fi
    fi # PHP_INSTALL=y
}
