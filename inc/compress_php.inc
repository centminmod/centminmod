php_ext_brotli() {
  if [[ "$PHP_BROTLI" = [yY] ]]; then
    echo "*************************************************"
    cecho "* Installing brotli PHP extension" $boldgreen
    echo "*************************************************"
      # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return 1
      # export PKG_CONFIG_PATH=/usr/lib64/pkgconfig:/usr/share/pkgconfig:/usr/local/nginx-dep/lib/pkgconfig
    echo "Downloading brotli PHP extension..."
    pushd "$DIR_TMP" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    rm -rf php-ext-brotli
    # a PHP slot build uses the slot's phpize and php-config and stops at the first failed step
    git clone --recursive --depth=1 https://github.com/kjdev/php-ext-brotli.git || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    cd php-ext-brotli || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure ${CMM_PHP_CONFIG:+--with-php-config="$CMM_PHP_CONFIG"} || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    time make -j$(nproc) || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    time make install || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    php_ext_slot_so brotli || return 1
    echo "extension=brotli.so" > "${CONFIGSCANDIR}/brotli.ini"
    echo
    php_fpm_apply reload
    echo
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri brotli
    echo
    popd
  fi
}

# a PHP slot build: the extension must be in the slot's extension dir before its ini is written
php_ext_slot_so() {
  [[ -z "${CMM_PHP_SLOT:-}" || -s "$(php_extension_dir)/$1.so" ]] && return 0
  echo "PHP slot $CMM_PHP_SLOT: $1.so is not in $(php_extension_dir)"
  return 1
}

# PKG CAPABILITY: the -devel package to install. A PHP slot build asks for it at the version of the
# installed package that provides CAPABILITY (a -devel package requires that exact version), so a
# library the primary PHP may link is added to, never upgraded; the plain name when rpm reports
# that nothing provides CAPABILITY, or outside a slot
php_ext_devel_pkg() {
  local out rc vr
  [[ -n "${CMM_PHP_SLOT:-}" ]] || { printf '%s\n' "$1"; return 0; }
  out=$(LC_ALL=C rpm -q --qf '%{VERSION}-%{RELEASE}\n' --whatprovides "$2" 2>/dev/null); rc=$?
  if [[ "$rc" -eq 0 ]]; then
    vr=$(sort -u <<< "$out")
    # one version-release, or none is asked for (an unpinned name could upgrade the library)
    if [[ -n "$vr" && "$vr" != *$'\n'* && "$vr" != *' '* ]]; then
      printf '%s\n' "$1-$vr"
      return 0
    fi
  elif [[ "$out" = "no package provides $2" ]]; then
    printf '%s\n' "$1"
    return 0
  fi
  # any other rpm failure is not taken as "not installed"
  echo "PHP slot $CMM_PHP_SLOT: cannot tell which $1 matches the installed $2" >&2
  return 1
}

php_ext_lzfour() {
  if [[ "$PHP_LZFOUR" = [yY] ]]; then
    echo "*************************************************"
    cecho "* Installing lz4 PHP extension" $boldgreen
    echo "*************************************************"
      # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return 1
    echo "Downloading lz4 PHP extension..."
    # a PHP slot build leaves the system lz4 library alone: php-ext-lz4 builds its bundled copy
    if [[ -z "${CMM_PHP_SLOT:-}" ]]; then
    pushd "$DIR_TMP"
    rm -rf lz4 
    git clone --depth=1 https://github.com/lz4/lz4
    cd lz4
    make clean
    time make -j$(nproc)
    time make install
    fi
    
    pushd "$DIR_TMP" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    rm -rf php-ext-lz4
    git clone --recursive --depth=1 https://github.com/kjdev/php-ext-lz4.git || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    cd php-ext-lz4 || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    make clean
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    time make -j$(nproc) || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    time make install || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    php_ext_slot_so lz4 || return 1
    echo "extension=lz4.so" > "${CONFIGSCANDIR}/lz4.ini"
    echo
    php_fpm_apply reload
    echo
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri lz4
    echo
    popd
  fi
}

php_ext_lzf() {
  if [[ "$PHP_LZF" = [yY] ]]; then
    echo "*************************************************"
    cecho "* Installing lzf PHP extension" $boldgreen
    echo "*************************************************"
      # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return 1
    echo "Downloading lzf PHP extension..."
    # the lzf command line tool: a PHP slot build skips it (the extension bundles liblzf)
    if [[ ! -f /usr/bin/lzf && -z "${CMM_PHP_SLOT:-}" ]]; then
      yum -y -q install liblzf
    fi
    pushd "$DIR_TMP" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    rm -rf php-ext-lzf
    git clone  --recursive --depth=1 https://github.com/php/pecl-file_formats-lzf php-ext-lzf || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    cd php-ext-lzf || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    make clean
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    time make -j$(nproc) || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    time make install || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    php_ext_slot_so lzf || return 1
    echo "extension=lzf.so" > "${CONFIGSCANDIR}/lzf.ini"
    echo
    php_fpm_apply reload
    echo
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri lzf
    echo
    popd
  fi
}

php_ext_zopfli() {
  if [[ "$PHP_ZOPFLI" = [yY] ]]; then
    echo "*************************************************"
    cecho "* Installing Zopfli PHP extension" $boldgreen
    echo "*************************************************"
      # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return 1
    echo "Downloading Zopfli PHP extension..."
    if [ ! -f /usr/bin/zopfli ]; then
      yum -y -q install zopfli
    fi
    pushd "$DIR_TMP"
    rm -rf php-ext-zopfli
    git clone --depth=1 https://github.com/kjdev/php-ext-zopfli
    cd php-ext-zopfli
    git submodule update --init
    phpize
    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=/usr/local/bin/php-config
    time make -j$(nproc)
    time make install
    echo "extension=zopfli.so" > "${CONFIGSCANDIR}/zopfli.ini"
    echo
    php_fpm_apply reload
    echo
    php --ri zopfli
    echo
    popd
  fi
}

php_ext_zstd() {
  if [[ "$PHP_ZSTD" = [yY] ]]; then
    echo "*************************************************"
    cecho "* Installing zstd PHP extension" $boldgreen
    echo "*************************************************"
      # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return 1
    echo "Downloading zstd PHP extension..."
    # the zstd command line tool: a PHP slot build skips it (the extension builds its bundled zstd)
    [[ -n "${CMM_PHP_SLOT:-}" ]] || zstdinstall
    pushd "$DIR_TMP" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    rm -rf php-ext-zstd
    git clone --recursive --depth=1 https://github.com/kjdev/php-ext-zstd.git || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    cd php-ext-zstd || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    # build the bundled zstd from the ZSTD_VER release instead of the submodule pin
    if (cd zstd && git fetch -q --depth=1 origin tag "v${ZSTD_VER}" && git checkout -q "v${ZSTD_VER}"); then
      echo "php-ext-zstd: bundled zstd v${ZSTD_VER}"
    else
      cecho "php-ext-zstd: zstd v${ZSTD_VER} checkout failed, using the bundled submodule version" $boldyellow
    fi
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    time make -j$(nproc) || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    time make install || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
    php_ext_slot_so zstd || return 1
    echo "extension=zstd.so" > "${CONFIGSCANDIR}/zstd.ini"
    echo
    php_fpm_apply reload
    echo
    "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri zstd
    echo
    popd
  fi
}