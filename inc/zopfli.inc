#######################################################
zopfliinstall() {
  if [[ "$PHP_INSTALL" = [yY] ]]; then
    if [[ "$PHPZOPFLI" = [yY] ]]; then
      PHPEXTDIRD=$(php_extension_dir)
      # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return 1
      # the zopfli command line tool: a PHP slot build skips it (the extension bundles zopfli)
      if [[ ! -f /usr/bin/zopfli && -z "${CMM_PHP_SLOT:-}" ]]; then
        yum -y -q install zopfli
      fi
      echo "*************************************************"
      cecho "* Installing Zopfli PHP extension" $boldgreen
      echo "*************************************************"
      echo "Downloading Zopfli PHP extension..."
      cd "$DIR_TMP" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
      rm -rf php-ext-zopfli
      # a PHP slot build uses the slot's phpize and php-config and stops at the first failed step
      git clone https://github.com/kjdev/php-ext-zopfli || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1

      cecho "Compiling Zopfli PHP extension..." $boldgreen   
      pwd
      echo "cd $DIR_TMP"
      cd "$DIR_TMP"
      cd "${DIR_TMP}/php-ext-zopfli" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
      git submodule update --init || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
      if [[ "$INITIALINSTALL" != [yY] ]]; then
          make clean
      fi
      "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
      CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
      make${MAKETHREADS} || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
      make install || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
      php_ext_slot_so zopfli || return 1
      
      #######################################################
      # check to see if zopfli.so already loaded in php.ini
      ZOPFLISOCHECK=`grep 'zopfli.so' "${CMM_PHP_INI:-/usr/local/lib/php.ini}"`
      ZOPFLISOCHECKB=$(grep 'zopfli.so' ${CONFIGSCANDIR}/zopfli.ini)
      PHPEXTDIRD=$(php_extension_dir)
      
      # a PHP slot build removed the ini first, and phpslot reads the extension as built only from it
      if [[ -z "$ZOPFLISOCHECK" || -z "$ZOPFLISOCHECKB" || -n "${CMM_PHP_SLOT:-}" ]]; then
          #echo "" >> /usr/local/lib/php.ini
          echo "extension=zopfli.so" > "${CONFIGSCANDIR}/zopfli.ini"
      else
          echo ""
          echo "zopfli.so already loaded in ${CONFIGSCANDIR}/zopfli.ini"
          echo "$ZOPFLISOCHECK"
          echo ""
      fi # zopfli.so check
  fi # PHPZOPFLI=y
fi # PHP_INSTALL=y
}