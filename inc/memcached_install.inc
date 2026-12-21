#######################################################
checkmcperf() {

cecho "Check if mcperf-${TWEMPERF_VER}.tar.gz exists" $boldyellow
if [ ! -f "${DIR_TMP}/mcperf-${TWEMPERF_VER}.tar.gz" ]; then

    cecho "Downloading mcperf tarball.." $boldgreen

twemperftarball
fi

}


checkmemcachedservertar() {

cecho "Check if memcached-${MEMCACHED_VERSION}.tar.gz exists" $boldyellow
if [ ! -f "${DIR_TMP}/memcached-${MEMCACHED_VERSION}.tar.gz" ]; then

    cecho "Downloading memcached server tarball.." $boldgreen

memcachetarball
fi

}

checklibevent() {

cecho "Check if release-${LIBEVENT_VERSION}-stable.tar.gz exists" $boldyellow
if [ ! -f "${DIR_TMP}/release-${LIBEVENT_VERSION}-stable.tar.gz" ]; then

    cecho "Downloading libevent..." $boldgreen

libeventtarball
#memcacheexttarball
#memcachedphptarball
#libmemcachedtarball
fi

}

checkmemcachedtar() {

cecho "Check if memcached-${MEMCACHEDPHP_VER}.tgz exists" $boldyellow
if [ ! -f "${DIR_TMP}/memcached-${MEMCACHEDPHP_VER}.tgz" ]; then

    cecho "Downloading memcached PHP extension.." $boldgreen

memcachedphptarball
#libmemcachedtarball
fi

}

checklibmemcachedtar() {

cecho "Check if libmemcached-${LIBMEMCACHED_VER}.tar.gz exists" $boldyellow
if [ ! -f "${DIR_TMP}/libmemcached-${LIBMEMCACHED_VER}.tar.gz" ]; then

    cecho "Downloading libmemcached.." $boldgreen

libmemcachedtarball
fi

}

checkigbinary() {
    PHPEXTDIRD=$(php_extension_dir)
    cecho "Checking for igbinary.so ..." $boldgreen
    cecho "Check if ${PHPEXTDIRD}/igbinary.so or ${CONFIGSCANDIR}/igbinary.ini exists" $boldyellow

    if [[ ! -f ${CONFIGSCANDIR}/igbinary.ini || ! -f "${PHPEXTDIRD}/igbinary.so" ]]; then
       funct_igbinaryinstall || return $?
       #echo "will need to reinstall memcached extensions if needed"
    fi
    
    # check for different igbinary versions
    if [ -f "${CMM_PHP_PREFIX:-/usr/local}/bin/php" ]; then
        if [[ "$("${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri igbinary | awk '/igbinary version/ {print $4}')" != "${IGBINARY_VERSION}" ]]; then
            cecho "Check for different igbinary versions ..." $boldgreen
            funct_igbinaryinstall || return $?
        fi
    fi
}

#######################################################
# restart memcached through its systemd unit on EL8+, creating the unit when missing
# (EL10 installs never got one), and keep the SysV service path for EL7/no systemd
memcached_service_restart() {
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ -d /run/systemd/system ]]; then
    if [ ! -f /usr/lib/systemd/system/memcached.service ] || ! grep -q '/usr/local/bin/memcached' /usr/lib/systemd/system/memcached.service; then
      echo "setup memcached service file"
      mkdir -p /etc/sysconfig/ /etc/systemd/system/memcached.service.d
      if [ ! -f /etc/sysconfig/memcached ]; then
        \cp -af "$CUR_DIR/config/memcached/memcached.sysconfig" /etc/sysconfig/memcached
      fi
      \cp -af "$CUR_DIR/config/memcached/memcached.service" /usr/lib/systemd/system/memcached.service
      if [ ! -f /etc/systemd/system/memcached.service.d/openfileslimit.conf ]; then
        printf '[Service]\nLimitNOFILE=524288\n' > /etc/systemd/system/memcached.service.d/openfileslimit.conf
      fi
      systemctl daemon-reload
      systemctl enable memcached
    fi
    systemctl restart memcached
  elif [ -x /etc/init.d/memcached ]; then
    # CentOS 6/7: the init script exists only once incmemcachedinstall has run
    service memcached stop
    service memcached start
  fi
}

# php-memcached needs --with-libmemcached-dir set to the prefix libmemcached
# was installed to: YUM packages use /usr and a source build uses /usr/local.
# Choose by where the headers are, not by which YUM repo files exist: the
# EL8-EL10 packages come from the base, CRB or EPEL repo.
memcached_libmemcached_dir() {
  if [[ "$LIBMEMCACHED_YUM" = [yY] && -f /usr/include/libmemcached/memcached.h ]]; then
    echo /usr
  else
    echo /usr/local
  fi
}

funct_memcachedreinstall() {
   if [[ "$CLANG_MEMCACHED" = [yY] ]]; then
      enable_clang
   else
      check_devtoolset_php
      enable_devtoolset || return 1
   fi

PHPEXTDIRD=$(php_extension_dir)

    echo "*************************************************"
    cecho "* Installing memcached" $boldgreen
    echo "*************************************************"

# a PHP slot build only builds the memcache/memcached PHP extensions: it leaves the
# memcached server, its user, libevent and libmemcached as the main install set them up
if [[ -z "${CMM_PHP_SLOT:-}" ]]; then
    if [ ! "$(grep -w 'memcached' /etc/passwd)" ]; then
      echo "Update memcached server setup"
      echo "Adding memcached user/group with UID 957 and GID 957, and adding to nginx group"
      groupadd -g 957 memcached
      adduser -u 957 -g 957 -s /sbin/nologin -M memcached >/dev/null
      usermod -aG nginx memcached >/dev/null
      id memcached
      SOCKETPATCH=y
    elif [[ "$(grep -w 'memcached' /etc/passwd)" && "$(grep -w 'nginx' /etc/passwd)" ]]; then
      if [[ "$(id memcached | grep -o nginx)" != 'nginx' ]]; then
        usermod -g 957 -aG nginx memcached >/dev/null
        id memcached
        SOCKETPATCH=y
      else
        # Ensure UID is 957 and GID is 957 even if memcached is already in nginx group
        if [ "$(id -u memcached)" -ne 957 ]; then
          usermod -u 957 memcached >/dev/null
          id memcached
          SOCKETPATCH=y
        fi
        if [ "$(id -g memcached)" -ne 957 ]; then
          groupmod -g 957 memcached
          usermod -g 957 memcached >/dev/null
          id memcached
          SOCKETPATCH=y
        fi
      fi
    fi
    if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
        if [[ "$(grep -w "USER=nobody" /etc/init.d/memcached)" && "$SOCKETPATCH" = [Yy] ]]; then
            echo "Changing memcached server user from nobody to memcached"
            sed -i 's|USER=nobody|USER=memcached|' /etc/init.d/memcached
            grep -w "USER=memcached" /etc/init.d/memcached
            echo "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch"
            if [[ -f "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch" && -f /etc/init.d/memcached ]]; then
                \cp -f "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch" /etc/init.d/memcached-socketfix.patch
                pushd /etc/init.d/
                patch -s < memcached-socketfix.patch >/dev/null 2>&1
                rm -rf memcached-socketfix.patch
                if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
                    systemctl daemon-reload
                fi
                if [ "$(ps -C memcached | grep -w memcached)" ]; then
                    /usr/bin/memcachedstop >/dev/null
                    /usr/bin/memcachedstart >/dev/null
                fi
                popd
            fi
        elif [[ "$SOCKETPATCH" = [Yy] ]]; then
            echo "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch"
            if [[ -f "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch" && -f /etc/init.d/memcached ]]; then
                \cp -f "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch" /etc/init.d/memcached-socketfix.patch
                pushd /etc/init.d/
                patch -s < memcached-socketfix.patch >/dev/null 2>&1
                rm -rf memcached-socketfix.patch
                if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
                    systemctl daemon-reload
                fi
                if [ "$(ps -C memcached | grep -w memcached)" ]; then
                    /usr/bin/memcachedstop >/dev/null
                    /usr/bin/memcachedstart >/dev/null
                fi
                popd
            fi
        fi
        if [[ ! "$(grep -w '\-a 0766' /etc/init.d/memcached)" ]]; then
        sed -i 's|0775|0766|g' /etc/init.d/memcached
        fi # 766 fix
    fi
fi # PHP slot: memcached user left alone

    echo "Downloading memcached..."
    cd "$DIR_TMP"

#download memcached, memcache, libevent

if [[ -z "${CMM_PHP_SLOT:-}" ]]; then
checkmcperf

checkmemcachedservertar

checklibevent

# memcached server no longer compiled with igbinary support so can skipp this check
# checkigbinary

if [[ "$LIBMEMCACHED_YUM" = [nN] ]]; then
    checklibmemcachedtar
fi
fi # PHP slot: no memcached server, libevent or libmemcached downloads

# a PHP slot (PHP 7.2+) never builds from this tarball: PHP 8 builds memcached from git and
# PHP 7 from memcached-${MEMCACHEDPHP_SEVENVER}, which memcachedphplocaltarball fetches below
[[ -n "${CMM_PHP_SLOT:-}" ]] || checkmemcachedtar

if [[ -z "${CMM_PHP_SLOT:-}" ]]; then
# Set LIBDIR
if [ "${ARCH}" == 'x86_64' ];
then
    LIBDIR='lib64'
else
    LIBDIR='lib'
fi

echo "$ARCH"
echo "$LIBDIR"

#############################################

if [[ "$FPMRPM_LIBEVENT" = [yY] && "$(uname -m)" = 'x86_64' ]]; then
    mkdir -p "$DIR_TMP/fpmrpm"
    cd "$DIR_TMP/fpmrpm"
    if [ -s libevent-2.0.21-1.x86_64.rpm ]; then
        cecho "libevent-2.0.21-1.x86_64.rpm found, skipping download..." $boldgreen
    else
        wget -${ipv_forceopt}v ${LOCALCENTMINMOD_MIRROR}/centminmodparts/customrpms/fpm/libevent-2.0.21-1.x86_64.rpm --tries=3
        rpm -Uvh libevent-2.0.21-1.x86_64.rpm
    fi
else
    cd "$DIR_TMP"
    #tar xfz release-${LIBEVENT_VERSION}-stable.tar.gz
    if [[ "$CENTOS_SIX" = '6' ]]; then
        # autogen.sh needs autoconf 2.67+ and libtool 2.4.2+ but CentOS 6 has 2.63 and 2.2.6,
        # so build from the release tarball, which ships a generated configure
        if [ ! -f "libevent-${LIBEVENT_VERSION}-stable/configure" ]; then
            wget ${WGETOPT} -O "libevent-${LIBEVENT_VERSION}-stable.tar.gz" "${LIBEVENTRELEASELINK}" --tries=3
            tar xzf "libevent-${LIBEVENT_VERSION}-stable.tar.gz"
        fi
        cd "libevent-${LIBEVENT_VERSION}-stable"
    else
        cd "libevent-release-${LIBEVENT_VERSION}-stable"
    fi
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        make clean
    fi
    if [[ "$CENTOS_SIX" != '6' ]]; then
        ./autogen.sh
    fi
    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --prefix="/usr/${LIBDIR}"
    make${MAKETHREADS}
    make install

fi # FPMRPM_LIBEVENT

echo "/usr/${LIBDIR}/lib/" > /etc/ld.so.conf.d/libevent-i386.conf
ldconfig

#############################################
    cecho "Compiling memcached..." $boldgreen

if [[ "$FPMRPM_MEMCACHED" = [yY] && "$(uname -m)" = 'x86_64' ]]; then
    mkdir -p $DIR_TMP/fpmrpm
    cd "$DIR_TMP/fpmrpm"
    if [ -s memcached-1.4.18-1.x86_64.rpm ]; then
        cecho "memcached-1.4.18-1.x86_64.rpm found, skipping download..." $boldgreen
    else
        wget -${ipv_forceopt}v ${LOCALCENTMINMOD_MIRROR}/centminmodparts/customrpms/fpm/memcached-1.4.18-1.x86_64.rpm --tries=3
        rpm -Uvh memcached-1.4.18-1.x86_64.rpm
        cd "${DIR_TMP}/memcached-${MEMCACHED_VERSION}"
        cp -f "$DIR_TMP/memcached-${MEMCACHED_VERSION}/scripts/memcached-tool" /usr/local/bin
    fi
else
    pwd
    echo "cd $DIR_TMP"
    cd "$DIR_TMP"
    #tar xzf memcached-${MEMCACHED_VERSION}.tar.gz
    if [ ! -d "${DIR_TMP}/memcached-${MEMCACHED_VERSION}" ]; then
        rm -rf "${DIR_TMP}/memcached-${MEMCACHED_VERSION}*"
        memcachetarball local
    fi
    cd "${DIR_TMP}/memcached-${MEMCACHED_VERSION}"
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        make clean
    fi
    MEMCACHED_VERSION_NUMERIC=$(echo $MEMCACHED_VERSION | awk -F. '{ printf("%d%03d%03d%03d\n", $1,$2,$3,$4); }')
    if [[ "$MEMCACHED_VERSION_NUMERIC" -ge '1005013000' && "$MEMCACHED_TLS" = [yY] ]]; then
        MEMCACHED_TLSOPTION=' --enable-tls'
    else
        MEMCACHED_TLSOPTION=""
    fi
    ./configure --with-libevent="/usr/${LIBDIR}" --enable-sasl --enable-sasl-pwdb${MEMCACHED_TLSOPTION}
    # ./configure --with-libevent=/usr/${LIBDIR} --enable-memcached --enable-memcached-igbinary --enable-memcached-json --with-php- config=/usr/local/bin/php-config
    make${MAKETHREADS}
    make install
    cp -f "$DIR_TMP/memcached-${MEMCACHED_VERSION}/scripts/memcached-tool" /usr/local/bin
fi # FPMRPM_MEMCACHED

    # if [[ -f /usr/local/bin/memcached && ! -f /usr/bin/memcached ]]; then
    #     setup_initd_memcached
    # fi

    cecho "Compiled memcached server..." $boldgreen

if [[ "$CENTOS_SIX" = '6' ]]; then
    pidof memcached >/dev/null && kill -9 $(pidof memcached)
elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    kill -9 $(pidof memcached)
fi
sleep 2
memcached_service_restart
fi # PHP slot: no libevent or memcached server build or restart

#############################################
# websupport-sk/pecl-memcache supports PHP 8.6 from its 8.6 release (GitHub only, PECL
# stays at 8.2); skip it at/above PHPMEMCACHE_MAXVERNUM until a newer PHP is supported
MEMCACHE_PHP_SKIP='n'
    if [[ "$PHP_INSTALL" = [yY] ]]; then
if [[ "$PHP_MEMCACHE" = [yY] ]]; then
    MEMCACHE_PHP_VERNUM=$("${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --vernum 2>/dev/null)
    if [[ -n "$MEMCACHE_PHP_VERNUM" && "$MEMCACHE_PHP_VERNUM" -ge "${PHPMEMCACHE_MAXVERNUM:-80700}" ]]; then
        MEMCACHE_PHP_SKIP='y'
        cecho "skipping memcache PHP extension - no upstream support for this PHP yet (memcached PHP extension is unaffected)" $boldyellow
        MEMCACHE_PHP_EXTDIR=$("${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --extension-dir 2>/dev/null)
        if [ -f "${CONFIGSCANDIR}/memcache.ini" ] && [ -n "$MEMCACHE_PHP_EXTDIR" ] && [ ! -f "${MEMCACHE_PHP_EXTDIR}/memcache.so" ]; then
            cecho "removing orphaned ${CONFIGSCANDIR}/memcache.ini" $boldyellow
            rm -f "${CONFIGSCANDIR}/memcache.ini"
        fi
    fi
fi
if [[ "$PHP_MEMCACHE" = [yY] ]] && [[ "$MEMCACHE_PHP_SKIP" != 'y' ]]; then
    PHPCURRENTVER=$("${CMM_PHP_CONFIG:-php-config}" --version | cut -d . -f1,2)
    if [[ "$PHPCURRENTVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPCURRENTVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPCURRENTVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPCURRENTVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPCURRENTVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPCURRENTVER" = '8.6' || "$PHPMUVER" = '8.6' || "$PHPVER_ID" -ge '80000' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]]; then
        echo
        if [[ "$PHPMUVER" = '8.0' || "$PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.6' || "$PHPCURRENTVER" = '8.6' || "$PHPVER_ID" -ge '80000' ]]; then
            echo "Compiling memcache PHP extension for PHP 8.x ..."
        else
            echo "Compiling memcache PHP extension for PHP 7.x ..."
        fi
    
        if [ -f /usr/bin/re2c ]; then
            if [[ "$(/usr/bin/re2c -v | awk '{print $2}')" != '0.14.3' ]]; then
                rerpm
            fi
        fi
        pushd "$DIR_TMP"
        if [[ "$PHPMUVER" = '8.0' || "$PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.6' || "$PHPCURRENTVER" = '8.6' || "$PHPVER_ID" -ge '80000' ]]; then
            rm -rf memcache-php8
            # pinned to the 8.6 release tag (PHP 8.0-8.6) rather than the main branch
            time git -c advice.detachedHead=false clone -b 8.6 https://github.com/websupport-sk/pecl-memcache.git memcache-php8
            cd memcache-php8 || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        else
            rm -rf memcache-php7
            time git clone -b NON_BLOCKING_IO_php7 https://github.com/websupport-sk/pecl-memcache.git memcache-php7
            cd memcache-php7 || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        fi
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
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
        if [[ "$PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' ]]; then
           # rollback to commit prior to memcache 4.0.1 release
           # https://github.com/websupport-sk/pecl-memcache/issues/38
           # git checkout 4a9e4ab0d1
           echo "skip git checkout 4a9e4ab0d1"
           # patch support https://github.com/websupport-sk/pecl-memcache/pull/30
           # wget -O memcache-php73.patch https://patch-diff.githubusercontent.com/raw/websupport-sk/pecl-memcache/pull/30.patch
           # patch -p1 < memcache-php73.patch
        elif [[ "$PHPCURRENTVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPCURRENTVER" = '7.4' || "$PHPMUVER" = '7.4' ]]; then
           # rollback to commit prior to memcache 4.0.1 release
           # https://github.com/websupport-sk/pecl-memcache/issues/38
           # git checkout 4a9e4ab0d1
           echo "skip git checkout 4a9e4ab0d1"
           # patch support https://github.com/websupport-sk/pecl-memcache/pull/30
           # wget -O memcache-php73.patch https://patch-diff.githubusercontent.com/raw/websupport-sk/pecl-memcache/pull/30.patch
           # patch -p1 < memcache-php73.patch
        elif [[ "$PHPCURRENTVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPCURRENTVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPCURRENTVER" = '7.2' || "$PHPMUVER" = '7.2' ]]; then
           # rollback to commit prior to memcache 4.0.1 release
           # https://github.com/websupport-sk/pecl-memcache/issues/38
           # git checkout 4a9e4ab0d1
           echo "skip git checkout 4a9e4ab0d1"
           #wget -O memcache-php73.patch https://patch-diff.githubusercontent.com/raw/websupport-sk/pecl-memcache/pull/30.patch
           #patch -p1 < memcache-php73.patch
        elif [[ "$PHPCURRENTVER" = '5.4' || "$PHPMUVER" = '5.4' || "$PHPCURRENTVER" = '5.5' || "$PHPMUVER" = '5.5' || "$PHPCURRENTVER" = '5.6' || "$PHPMUVER" = '5.6' ]]; then
           # rollback to commit prior to memcache 4.0.1 release
           # https://github.com/websupport-sk/pecl-memcache/issues/38
           # git checkout 4a9e4ab0d1
           echo "skip git checkout 4a9e4ab0d1"
        fi
        "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --enable-memcache --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        make${MAKETHREADS} || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        make install || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        cecho "PHP memcache extension installed" $boldgreen
        popd
    else
        cecho "Compiling PHP memcache extension..." $boldgreen
        pwd
        echo "cd $DIR_TMP"
        cd "$DIR_TMP"
    
        if [ -f /usr/bin/re2c ]; then
            if [[ "$(/usr/bin/re2c -v | awk '{print $2}')" != '0.14.3' ]]; then
                rerpm
            fi
        fi
    
        #tar -xvf memcache-${MEMCACHE_VERSION}.tgz
        if [ ! -d "${DIR_TMP}/memcache-${MEMCACHE_VERSION}" ]; then
            rm -rf "${DIR_TMP}/memcache-${MEMCACHE_VERSION}*"
            memcacheextlocaltarball
        fi
        cd "${DIR_TMP}/memcache-${MEMCACHE_VERSION}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --enable-memcache --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        make${MAKETHREADS} || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        make install || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
        cecho "PHP memcache extension installed" $boldgreen
    
    fi
    # phpslot reads memcache.ini as built: the memcache.ini step below runs only with PHP_MEMCACHED='y'
    if [[ -n "${CMM_PHP_SLOT:-}" ]]; then
        if [[ ! -s "${PHPEXTDIRD}/memcache.so" ]]; then
            echo "PHP slot $CMM_PHP_SLOT: memcache.so is not in ${PHPEXTDIRD}"
            return 1
        fi
        echo "extension=${PHPEXTDIRD}/memcache.so" > "${CONFIGSCANDIR}/memcache.ini" || return 1
    fi
elif [[ "$PHP_MEMCACHE" != [yY] ]]; then
    # if PHP_MEMCACHE=n remove memcache PHP extension setting file; a PHP slot builds the one
    # it was asked for here, and php_slot_extensions decides which of its inis stay
    [[ -n "${CMM_PHP_SLOT:-}" ]] || rm -rf "${CONFIGSCANDIR}/memcache.ini"
fi # PHP_MEMCACHE = y
    fi # PHP_INSTALL=y

#############################################
MEMCACHED_PHP_SKIP='n'
if [[ "$PHP_MEMCACHED" = [yY] ]]; then
if [[ -n "${CMM_PHP_SLOT:-}" ]]; then
    # a PHP slot builds against the libmemcached the main install has and installs none
    if [[ ! -f "$(memcached_libmemcached_dir)/include/libmemcached/memcached.h" ]]; then
        MEMCACHED_PHP_SKIP='y'
        echo "PHP slot $CMM_PHP_SLOT: skipping memcached: libmemcached development headers are not installed (install memcached for the main PHP with centmin.sh menu 10 first)"
    fi
elif [[ "$LIBMEMCACHED_YUM" = [yY] ]]; then
    if [[ "$CENTOS_TEN" -eq '10' ]]; then
        cecho "Installing libmemcached via EPEL YUM repo ..." $boldgreen
        ${YUMDNFBIN}${CACHESKIP} -q -y install libmemcached-awesome libmemcached-awesome-devel --enablerepo=epel --disablerepo=remi --disableplugin=priorities
    elif [[ "$CENTOS_NINE" -eq '9' ]]; then
        cecho "Installing libmemcached via crb YUM repo ..." $boldgreen
        ${YUMDNFBIN}${CACHESKIP} -q -y install libmemcached-awesome libmemcached-awesome-devel --disablerepo=remi --disablerepo=epel --disableplugin=priorities
    elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
        cecho "Installing libmemcached via CentOS base YUM repo ..." $boldgreen
        ${YUMDNFBIN}${CACHESKIP} -q -y install libmemcached libmemcached-devel --disablerepo=remi --disablerepo=epel --disableplugin=priorities
    elif [[ "$CENTOS_SEVEN" -eq '7' ]]; then
        cecho "Installing libmemcached via CentOS base YUM repo ..." $boldgreen
        if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
            ${YUMDNFBIN}${CACHESKIP} -q -y install libmemcached libmemcached-devel --disablerepo=remi --disablerepo=epel --disablerepo=rpmforge --disableplugin=priorities
        else
            ${YUMDNFBIN}${CACHESKIP} -q -y install libmemcached libmemcached-devel --disablerepo=remi --disablerepo=epel --disableplugin=priorities
        fi
    elif [[ "$CENTOS_SEVEN" != '7' && -f /etc/yum.repos.d/remi.repo ]]; then
        cecho "Installing libmemcached via REMI YUM repo ..." $boldgreen
        ${YUMDNFBIN}${CACHESKIP} -q -y install libmemcached-last libmemcached-last-devel --enablerepo=remi --disableplugin=priorities
    else    
        cecho "Compiling libmemcached-${LIBMEMCACHED_VER} ..." $boldgreen
        pwd
        echo "cd $DIR_TMP"
        cd "$DIR_TMP"
        #tar xvzf libmemcached-${LIBMEMCACHED_VER}.tar.gz
        # no YUM package on this OS, so the source is needed even with LIBMEMCACHED_YUM='y'
        if [ ! -d "${DIR_TMP}/libmemcached-${LIBMEMCACHED_VER}" ]; then
            libmemcachedtarball
        fi
        if [ ! -d "${DIR_TMP}/libmemcached-${LIBMEMCACHED_VER}" ]; then
            cecho "Error: libmemcached-${LIBMEMCACHED_VER} source not available, cannot compile libmemcached" $boldgreen
            checklogdetails
            return 1
        fi
        cd "${DIR_TMP}/libmemcached-${LIBMEMCACHED_VER}"
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        # GCC 9 rejects memflush.cc's pointer == false comparisons
        sed -i 's|opt_servers == false|!opt_servers|' clients/memflush.cc
        ./config/autorun.sh
        ./configure
        time make${MAKETHREADS}
        time make install
        cecho "libmemcached installed" $boldgreen
    fi # centos not 7
else    
    cecho "Compiling libmemcached-${LIBMEMCACHED_VER} ..." $boldgreen
    pwd
    echo "cd $DIR_TMP"
    cd "$DIR_TMP"
    #tar xvzf libmemcached-${LIBMEMCACHED_VER}.tar.gz
    if [ ! -d "${DIR_TMP}/libmemcached-${LIBMEMCACHED_VER}" ]; then
        rm -rf "${DIR_TMP}/libmemcached-${LIBMEMCACHED_VER}*"
        libmemcachedlocaltarball
    fi
    cd "${DIR_TMP}/libmemcached-${LIBMEMCACHED_VER}"
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        make clean
    fi
    # GCC 9 rejects memflush.cc's pointer == false comparisons
    sed -i 's|opt_servers == false|!opt_servers|' clients/memflush.cc
    ./config/autorun.sh
    ./configure
    time make${MAKETHREADS}
    time make install
    cecho "libmemcached installed" $boldgreen
fi 
wait

    if [[ "$PHP_INSTALL" = [yY] ]]; then
if [[ "$MEMCACHED_PHP_SKIP" != 'y' ]]; then
#############################################
    cecho "Compiling PHP memcached-${MEMCACHEDPHP_VER} extension..." $boldgreen

    pwd
    echo "cd $DIR_TMP"
    cd "$DIR_TMP"

if [ -f /usr/bin/re2c ]; then
    if [[ "$(/usr/bin/re2c -v | awk '{print $2}')" != '0.14.3' ]]; then
        rerpm
    fi
fi

# the PHP 8 checks below need the installed PHP branch even when the memcache block
# above was skipped (PHPMEMCACHE_MAXVERNUM) or PHP_MEMCACHE='n'
PHPCURRENTVER=$("${CMM_PHP_CONFIG:-php-config}" --version | cut -d . -f1,2)
"${CMM_PHP_CONFIG:-php-config}" --version | cut -d . -f1,2 | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
PHPSEVEN_CHECKVER=$?
echo "$PHPSEVEN_CHECKVER"

if [[ "$PHPMUVER" > 7 || "$PHPSEVEN_CHECKVER" = '0' ]]; then
    MEMCACHEDPHP_VER="$MEMCACHEDPHP_SEVENVER"
    PHPEXT_MEMCACHEDLINKFILE="memcached-${MEMCACHEDPHP_VER}.tgz"
    PHPEXT_MEMCACHEDLINK="https://pecl.php.net/get/${PHPEXT_MEMCACHEDLINKFILE}"
    PHPEXT_MEMCACHEDLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/memcached/${PHPEXT_MEMCACHEDLINKFILE}"
    echo
    if [[ "$PHPMUVER" = '8.0' || "$PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.6' || "$PHPCURRENTVER" = '8.6' || "$PHPVER_ID" -ge '80000' ]]; then
        echo "compiling memcached PHP extension for PHP 8.x ..."
    else
        echo "compiling memcached PHP extension for PHP 7.x ..."
    fi
    echo "PHPMUVER = $PHPMUVER"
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
    if [[ "$PHPMUVER" = '8.0' || "$PHPCURRENTVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPCURRENTVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPCURRENTVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPCURRENTVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPCURRENTVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPCURRENTVER" = '8.5' || "$PHPMUVER" = '8.6' || "$PHPCURRENTVER" = '8.6' || "$PHPVER_ID" -ge '80000' ]]; then
      pushd "$DIR_TMP"
      rm -rf memcached-php8
      time git clone --depth=1 https://github.com/php-memcached-dev/php-memcached.git memcached-php8
      popd
      cd "${DIR_TMP}/memcached-php8" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    else
      if [ ! -d "${DIR_TMP}/memcached-${MEMCACHEDPHP_VER}" ]; then
          rm -rf "${DIR_TMP}/memcached-${MEMCACHEDPHP_VER}*"
          memcachedphplocaltarball
      fi
      cd "${DIR_TMP}/memcached-${MEMCACHEDPHP_VER}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    fi
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        make clean
    fi
    "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --enable-memcached-json --with-libmemcached-dir="$(memcached_libmemcached_dir)" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    if make${MAKETHREADS} && make install; then
        cecho "memcached PHP extension installed" $boldgreen
    else
        cecho "memcached PHP extension build failed, see the output above" $boldyellow
        [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    fi
else
    echo
    echo "compiling memcached PHP extension ${MEMCACHEDPHP_VER} ..."
    if [ ! -d "${DIR_TMP}/memcached-${MEMCACHEDPHP_VER}" ]; then
        rm -rf "${DIR_TMP}/memcached-${MEMCACHEDPHP_VER}*"
        memcachedphplocaltarball
    fi
    cd "${DIR_TMP}/memcached-${MEMCACHEDPHP_VER}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        make clean
    fi
    "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --enable-memcached-json --with-libmemcached-dir="$(memcached_libmemcached_dir)" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    if make${MAKETHREADS} && make install; then
        cecho "memcached PHP extension installed" $boldgreen
    else
        cecho "memcached PHP extension build failed, see the output above" $boldyellow
        [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    fi
fi # php 7 or not
if [[ -n "${CMM_PHP_SLOT:-}" && ! -s "${PHPEXTDIRD}/memcached.so" ]]; then
    echo "PHP slot $CMM_PHP_SLOT: memcached.so is not in ${PHPEXTDIRD}"
    return 1
fi
fi # MEMCACHED_PHP_SKIP

#############################################
#     cecho "Compiling twemperf-${TWEMPERF_VER}..." $boldgreen

# cd "$DIR_TMP"
# echo "cd twemperf-${TWEMPERF_VER}"
# cd twemperf-${TWEMPERF_VER}
#if [[ "$INITIALINSTALL" != [yY] ]]; then
#    make clean
#fi
# ./configure
# make${MAKETHREADS}
# make install

#######################################################
# check to see if memcache.so already loaded in php.ini

MEMCACHESOCHECK=$(grep 'memcache.so' "${CMM_PHP_INI:-/usr/local/lib/php.ini}")
echo "check ${CONFIGSCANDIR}/memcache.ini"
MEMCACHESOCHECKB=$(grep 'memcache.so' "${CONFIGSCANDIR}/memcache.ini")
PHPEXTDIR=$(php_extension_dir)

if [[ -z "$MEMCACHESOCHECK" || -z "$MEMCACHESOCHECKB" ]]; then
    echo ""
    if [[ "$PHP_MEMCACHE" = [yY] ]] && [[ "$MEMCACHE_PHP_SKIP" != 'y' ]]; then
        echo ""
        echo "extension=${PHPEXTDIR:+$PHPEXTDIR/}memcache.so" > "${CONFIGSCANDIR}/memcache.ini"
    fi
else
    echo ""
    echo "memcache.so already loaded in ${CONFIGSCANDIR}/memcache.ini"
    echo "$MEMCACHESOCHECK"
    echo ""
fi # memcache.so check

#######################################################
# check to see if memcached.so already loaded in php.ini

MEMCACHEDSOCHECK=$(grep 'memcached.so' "${CMM_PHP_INI:-/usr/local/lib/php.ini}")
echo "check ${CONFIGSCANDIR}/memcached.ini"
MEMCACHEDSOCHECKB=$(grep 'memcached.so' "${CONFIGSCANDIR}/memcached.ini")
PHPEXTDIRD=$(php_extension_dir)

if [[ -z "$MEMCACHEDSOCHECK" || -z "$MEMCACHEDSOCHECKB" ]]; then
    echo ""
    if [[ "$PHP_MEMCACHED" = [yY] && "$MEMCACHED_PHP_SKIP" != 'y' && ! -f "${PHPEXTDIRD}/memcached.so" ]]; then
        # a failed build leaves no memcached.so, and an ini for it only makes PHP log "Unable to
        # load dynamic library": without memcached.ini, centmin.sh menu 5 retries the build
        cecho "memcached.so is not in ${PHPEXTDIRD:-the PHP extension directory}: ${CONFIGSCANDIR}/memcached.ini not written" $boldyellow
    elif [[ "$PHP_MEMCACHED" = [yY] ]] && [[ "$MEMCACHED_PHP_SKIP" != 'y' ]]; then
        echo ""
        echo "extension=${PHPEXTDIRD:+$PHPEXTDIRD/}memcached.so" > "${CONFIGSCANDIR}/memcached.ini"
        echo "memcached.sess_connect_timeout=3000" >> "${CONFIGSCANDIR}/memcached.ini"
        echo "; http://php.net/manual/en/memcached.configuration.php" >> "${CONFIGSCANDIR}/memcached.ini"
        echo "memcached.sess_consistent_hash=0" >> "${CONFIGSCANDIR}/memcached.ini"
        echo "memcached.sess_number_of_replicas=0" >> "${CONFIGSCANDIR}/memcached.ini"
        echo "memcached.sess_randomize_replica_read=0" >> "${CONFIGSCANDIR}/memcached.ini"
        echo "memcached.sess_remove_failed=0" >> "${CONFIGSCANDIR}/memcached.ini"
        echo "memcached.sess_binary=0" >> "${CONFIGSCANDIR}/memcached.ini"
    fi
else
    echo ""
    echo "memcached.so already loaded in ${CONFIGSCANDIR}/memcached.ini"
    echo "$MEMCACHEDSOCHECK"
    echo ""
fi # memcached.so check

        if [[ "$CLANG_MEMCACHED" = [yY] ]]; then
            unset CC
            unset CXX
            unset CFLAGS
            #unset CCACHE_CPP2
            export CC="ccache /usr/bin/gcc"
            export CXX="ccache /usr/bin/g++"
            CLANG_CFLAGOPT=""
            CFLAGS=""            
        fi   

else
    # if PHP_MEMCACHED=n remove memcached PHP extension setting file (a PHP slot: see memcache above)
    [[ -n "${CMM_PHP_SLOT:-}" ]] || rm -rf "${CONFIGSCANDIR}/memcached.ini"
fi # PHP_MEMCACHED = y

    fi # PHP_INSTALL=y

if [[ -z "${CMM_PHP_SLOT:-}" ]]; then
if [[ "$CENTOS_SIX" = '6' ]]; then
    pidof memcached >/dev/null && kill -9 $(pidof memcached)
elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    kill -9 $(pidof memcached)
fi
sleep 2
memcached_service_restart
echo
php_fpm_apply restart
echo
journalctl -xe -u php-fpm --no-pager | tail -20
fi # PHP slot: memcached server and PHP-FPM are not restarted
echo
echo "memcached -V"
memcached -V
echo
echo "php --ri memcache"
"${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri memcache
echo
echo "php --ri memcached"
"${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri memcached
echo
cecho "memcache/memcached routines completed" $boldgreen
}


#######################################################
incmemcachedinstall() {

if [[ "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    mkdir -p /etc/init.d
fi
if [[ "$MEMCACHED_INSTALL" = [yY] ]]; then
    MEMCINSTALL='y'
    nomemcachedservers='1'
fi

#ASK "Install Memcached Server? (default uses 8MB RAM each) [y/n] "
if [[ "$MEMCINSTALL" = [yY] ]]; then
    funct_memcachedreinstall || return 1
    cd "$SCRIPT_DIR"

    # only run for CentOS 7
    if [[ "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        echo "setup memcached service file"
        mkdir -p /etc/sysconfig/
        if [ ! -f /etc/sysconfig/memcached ]; then
          \cp -af "$CUR_DIR/config/memcached/memcached.sysconfig" /etc/sysconfig/memcached
        fi
        \cp -af "$CUR_DIR/config/memcached/memcached.service" /usr/lib/systemd/system/memcached.service
        mkdir -p /etc/systemd/system/memcached.service.d
        if [[ ! -f /etc/systemd/system/memcached.service.d/openfileslimit.conf && -d /etc/systemd/system/memcached.service.d/ ]]; then
cat > "/etc/systemd/system/memcached.service.d/openfileslimit.conf" <<TDG
[Service]
LimitNOFILE=524288
TDG
        fi
        systemctl daemon-reload
        systemctl start memcached
        systemctl enable memcached
    elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
        echo "setup memcached service file"
        mkdir -p /etc/sysconfig/
        if [ ! -f /etc/sysconfig/memcached ]; then
          \cp -af "$CUR_DIR/config/memcached/memcached.sysconfig" /etc/sysconfig/memcached
        fi
        \cp -af "$CUR_DIR/config/memcached/memcached.service" /usr/lib/systemd/system/memcached.service
        mkdir -p /etc/systemd/system/memcached.service.d
        if [[ ! -f /etc/systemd/system/memcached.service.d/openfileslimit.conf && -d /etc/systemd/system/memcached.service.d/ ]]; then
cat > "/etc/systemd/system/memcached.service.d/openfileslimit.conf" <<TDG
[Service]
LimitNOFILE=524288
TDG
        fi
        systemctl daemon-reload
        systemctl start memcached
        systemctl enable memcached
    elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]]; then
        # CentOS 6 and 7: SysV init script started at boot by chkconfig
        #######################################################
        # check /etc/init.d/memcached
        if [[ ! -f /etc/init.d/memcached ]]; then
            echo "Setup /etc/init.d/memcached with $nomemcachedservers Memcached servers"
            
            if [[ "$nomemcachedservers" = '1' ]]; then
                echo "setup /etc/init.d/memcached"
                echo "cp $CUR_DIR/config/memcached/memcached /etc/init.d/memcached"
                cp "$CUR_DIR/config/memcached/memcached" /etc/init.d/memcached
            fi
            
            if [[ "$nomemcachedservers" = '2' ]]; then
                echo "setup /etc/init.d/memcached"
                echo "cp $CUR_DIR/config/memcached/memcached2 /etc/init.d/memcached"
                cp "$CUR_DIR/config/memcached/memcached2" /etc/init.d/memcached
            fi
        fi # check /etc/init.d/memcached
        
        if [[ ! "$(grep PIDA /etc/init.d/memcached)" ]]; then
            # ensure newest init.d/memcached file is in place
            echo "Check /etc/init.d/memcached for PIDA / PIDB options"
        
            # transfer existing MEMSIZE memory allocation to newer init.d/memcached file
            MEMCACHED_EXISTMEMSIZE=$(awk -F "=" '/^MEMSIZE/ {print $2}' /etc/init.d/memcached)
            
            if [[ "$nomemcachedservers" = '1' ]]; then
                echo "setup /etc/init.d/memcached"
                echo "\cp -f $CUR_DIR/config/memcached/memcached /etc/init.d/memcached"
                \cp -f "$CUR_DIR/config/memcached/memcached" /etc/init.d/memcached
                sed -i "s|^MEMSIZE=.*|MEMSIZE=$MEMCACHED_EXISTMEMSIZE|" /etc/init.d/memcached
            fi
            
            if [[ "$nomemcachedservers" = '2' ]]; then
                echo "setup /etc/init.d/memcached"
                echo "\cp -f $CUR_DIR/config/memcached/memcached2 /etc/init.d/memcached"
                \cp -f "$CUR_DIR/config/memcached/memcached2" /etc/init.d/memcached
                sed -i "s|^MEMSIZE=.*|MEMSIZE=$MEMCACHED_EXISTMEMSIZE|" /etc/init.d/memcached
            fi
        fi # check /etc/init.d/memcached for PIDA/PIDB
        
        # add check for Windows CLRF line endings
        if [ ! -f /usr/bin/file ]; then
            yum -q -y install file
        fi
        if [[ $(file /etc/init.d/memcached) =~ CRLF && -f /etc/init.d/memcached ]]; then
            if [ ! -f /usr/bin/dos2unix ]; then
                yum -q -y install dos2unix
            fi
            echo "detected CRLF line endings converting to Unix LF"
            dos2unix /etc/init.d/memcached
        fi
        
        chmod +x /etc/init.d/memcached
        chkconfig --add memcached
        chkconfig --level 345 memcached on
    fi
    service memcached start

    echo "*************************************************"
    cecho "* memcached installed" $boldgreen
    echo "*************************************************"

fi

}

#######################################################
setup_initd_memcached() {
    if [[ "$CENTOS_NINE" -eq '9' ]]; then
        mkdir -p /etc/init.d
    fi
    if [[ "$MEMCACHED_INSTALL" = [yY] ]]; then
        nomemcachedservers='1'
    fi
    
    pushd "$SCRIPT_DIR"
    if [[ ! -f /etc/init.d/memcached ]]; then
        echo "Setup /etc/init.d/memcached with $nomemcachedservers Memcached servers"
        
        if [[ "$nomemcachedservers" = '1' ]]; then
            echo "setup /etc/init.d/memcached"
            echo "cp $CUR_DIR/config/memcached/memcached /etc/init.d/memcached"
            cp "$CUR_DIR/config/memcached/memcached" /etc/init.d/memcached
        fi
        
        if [[ "$nomemcachedservers" = '2' ]]; then
            echo "setup /etc/init.d/memcached"
            echo "cp $CUR_DIR/config/memcached/memcached2 /etc/init.d/memcached"
            cp "$CUR_DIR/config/memcached/memcached2" /etc/init.d/memcached
        fi
    fi # check /etc/init.d/memcached
    
    if [[ ! "$(grep PIDA /etc/init.d/memcached)" ]]; then
        # ensure newest init.d/memcached file is in place
        echo "Check /etc/init.d/memcached for PIDA / PIDB options"
    
        # transfer existing MEMSIZE memory allocation to newer init.d/memcached file
        MEMCACHED_EXISTMEMSIZE=$(awk -F "=" '/^MEMSIZE/ {print $2}' /etc/init.d/memcached)
        
        if [[ "$nomemcachedservers" = '1' ]]; then
            echo "setup /etc/init.d/memcached"
            echo "\cp -f $CUR_DIR/config/memcached/memcached /etc/init.d/memcached"
            \cp -f "$CUR_DIR/config/memcached/memcached" /etc/init.d/memcached
            sed -i "s|^MEMSIZE=.*|MEMSIZE=$MEMCACHED_EXISTMEMSIZE|" /etc/init.d/memcached
        fi
        
        if [[ "$nomemcachedservers" = '2' ]]; then
            echo "setup /etc/init.d/memcached"
            echo "\cp -f $CUR_DIR/config/memcached/memcached2 /etc/init.d/memcached"
            \cp -f "$CUR_DIR/config/memcached/memcached2" /etc/init.d/memcached
            sed -i "s|^MEMSIZE=.*|MEMSIZE=$MEMCACHED_EXISTMEMSIZE|" /etc/init.d/memcached
        fi
    fi # check /etc/init.d/memcached for PIDA/PIDB
    
    # add check for Windows CLRF line endings
    if [ ! -f /usr/bin/file ]; then
        yum -q -y install file
    fi
    if [[ $(file /etc/init.d/memcached) =~ CRLF && -f /etc/init.d/memcached ]]; then
        if [ ! -f /usr/bin/dos2unix ]; then
            yum -q -y install dos2unix
        fi
        echo "detected CRLF line endings converting to Unix LF"
        dos2unix /etc/init.d/memcached
    fi
    
    chmod +x /etc/init.d/memcached
    chkconfig --add memcached
    chkconfig --level 345 memcached on
    service memcached start
    popd
}