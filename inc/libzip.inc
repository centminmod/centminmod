check_pythonthree_six() {
  if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
  # if [[ "$(echo "$CENTOSVER" | sed -e 's|\.||g')" -ge '77' ]]; then
    # CentOS 7.7+ already have native python 3.6 yum packages
    # via python3 and python3-libs so no longer require EPEL python36 packages
    if [[ "$CENTOS_SEVEN" -eq '7' && -z "$(rpm -qa python3)" ]]; then
      yum -q -y install python3
    fi
    if [[ "$CENTOS_SEVEN" -eq '7' && -z "$(rpm -qa python3-libs)" ]]; then
      yum -q -y install python3-libs
    fi
  # else
  #   if [[ "$CENTOS_SEVEN" -eq '7' && "$(yum list python36 -q 2>&1 | grep -o No)" = 'No' ]]; then
  #     # workaround for premature EPEL python36 package retirement before CentOS 7.7 is ready
  #     # https://community.centminmod.com/threads/18142/
  #     if [ ! -f "${DIR_TMP}/python36-libs-3.6.8-1.el7.x86_64.rpm" ]; then
  #       wget -4 -q -O "${DIR_TMP}/python36-libs-3.6.8-1.el7.x86_64.rpm" ${LOCALCENTMINMOD_MIRROR}/centminmodparts/epel/el7/x86_64/python36-libs-3.6.8-1.el7.x86_64.rpm
  #     fi
  #     if [ ! -f "${DIR_TMP}/python36-3.6.8-1.el7.x86_64.rpm" ]; then
  #       wget -4 -q -O "${DIR_TMP}/python36-3.6.8-1.el7.x86_64.rpm" ${LOCALCENTMINMOD_MIRROR}/centminmodparts/epel/el7/x86_64/python36-3.6.8-1.el7.x86_64.rpm
  #     fi
  #     yum -y localinstall "${DIR_TMP}/python36-3.6.8-1.el7.x86_64.rpm" "${DIR_TMP}/python36-libs-3.6.8-1.el7.x86_64.rpm"
  #   fi
  #   if [[ "$CENTOS_SEVEN" -eq '7' && "$(yum list python36-libs -q 2>&1 | grep -o No)" = 'No' ]]; then
  #     # workaround for premature EPEL python36 package retirement before CentOS 7.7 is ready
  #     # https://community.centminmod.com/threads/18142/
  #     if [ ! -f "${DIR_TMP}/python36-libs-3.6.8-1.el7.x86_64.rpm" ]; then
  #       wget -4 -q -O "${DIR_TMP}/python36-libs-3.6.8-1.el7.x86_64.rpm" ${LOCALCENTMINMOD_MIRROR}/centminmodparts/epel/el7/x86_64/python36-libs-3.6.8-1.el7.x86_64.rpm
  #     fi
  #     yum -y localinstall "${DIR_TMP}/python36-libs-3.6.8-1.el7.x86_64.rpm"
  #   fi
  fi
}

libzip_remove() {
  # a PHP slot build never removes a libzip the primary PHP may still link;
  # the next primary menu 5 run does this cleanup
  if [[ -n "${CMM_PHP_SLOT:-}" ]]; then
    if [[ -f /usr/local/include/zip.h ]] || { [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] && -f "$(rpm -ql libzip | grep -m1 '.so')" ]]; }; then
      echo "PHP slot build: leaving the older libzip in place for the primary PHP; menu 5 removes it"
    fi
    return 0
  fi
  if [[ -f /usr/local/include/zip.h ]]; then
    # EL8/EL9 uses remi-libzip package now so no longer uses custom libzip_install
    echo "EL8/EL9 detected: removing older custom libzip from /usr/local"
    rm -rf /usr/local/include/zip.h
    rm -rf /usr/local/include/zipconfig.h
    rm -rf /usr/local/share/man/man1/zip*
    rm -rf /usr/local/share/man/man3/zip*
    rm -f /usr/local/lib64/libzip.so*
    rm -rf /usr/local/lib64/pkgconfig/libzip.pc
    ldconfig
  fi
  if [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] && -f "$(rpm -ql libzip | grep -m1 '.so')" ]]; then
    # remove ImageMgick7 installed libzip
    yum -y remove libzip libzip-devel
  fi
}

libzip_install() {
  # a PHP slot build uses the libzip an earlier primary build installed, so the host's
  # libzip changes only with a primary menu 5 run
  if [[ -n "${CMM_PHP_SLOT:-}" && -f /etc/ld.so.conf.d/libzip.conf && -f /usr/local/include/zip.h ]]; then
    echo "PHP slot build: using the installed libzip"
    return 0
  fi
  check_pythonthree_six
  if [ ! -f /usr/bin/cmake3 ]; then
      echo
      echo "yum -y install cmake3"
      yum -y install cmake3
      echo
  fi
  # a PHP slot build never removes packages the primary PHP may link
  if [[ -z "${CMM_PHP_SLOT:-}" && "$(rpm -ql libzip5-devel | grep -o 'libzip.so' )" = 'libzip.so' ]]; then
      yum -y remove libzip5 libzip5-devel --enablerepo=remi
  fi
  pushd "$DIR_TMP"
  cecho "Download ${LIBZIP_LINKFILE} ..." $boldyellow
  if [ -s "${LIBZIP_LINKFILE}" ]; then
      cecho "${LIBZIP_LINKFILE} found, skipping download..." $boldgreen
  else
      echo "wget --progress=bar $LIBZIP_LINK --tries=3"
      wget --progress=bar $LIBZIP_LINK --tries=3
      ERROR=$?
      if [[ "$ERROR" != '0' ]]; then
          cecho "Error: ${LIBZIP_LINKFILE} download failed." $boldgreen
      else 
          cecho "Download done." $boldyellow
      fi
  fi
  tar xvzf ${LIBZIP_LINKFILE}
  cd libzip-${LIBZIP_VER}
  rm -rf build
  mkdir -p build
  cd build/

  # Conditional OpenSSL configuration for CentOS 7 + PHP_CUSTOMSSL_FORCE
  # Prevents libzip from linking against system OpenSSL 1.0.2 which causes symbol conflicts
  if [[ "$CENTOS_SEVEN" = '7' && "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
    LIBZIP_OPENSSL_OPT="-DOPENSSL_ROOT_DIR=/opt/openssl"
    LIBZIP_RPATH_OPT="-Wl,-rpath,/opt/openssl/lib64"
    echo "----------------------------------------------------------------------"
    echo "Building libzip with custom OpenSSL 1.1.1w"
    echo "OpenSSL Path: /opt/openssl"
    echo "RPATH: /opt/openssl/lib64"
    echo "----------------------------------------------------------------------"
  else
    LIBZIP_OPENSSL_OPT=""
    LIBZIP_RPATH_OPT=""
  fi

  cmake3 .. \
  -DCMAKE_C_FLAGS="-fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" \
  -DCMAKE_CXX_FLAGS="-fPIC -O2" \
  -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,relro,-z,now -pie ${LIBZIP_RPATH_OPT}" \
  ${LIBZIP_OPENSSL_OPT}
  make${MAKETHREADS}
  make install
    if [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
      if [[ "$(uname -m)" = 'x86_64' ]]; then
        LIBDIR_LIBZIP='lib64'
      else
        LIBDIR_LIBZIP='lib'
      fi
      # PHP 7.4 not finding libzip paths
      export LIBZIP_CFLAGS='-I/usr/local/include'
      export LIBZIP_LIBS="-L/usr/local/${LIBDIR_LIBZIP} -lzip"
      LIBZIP_LD_PATH="/usr/local/${LIBDIR_LIBZIP}:"
      LIBZIP_OPT=" --with-libzip=/usr/local/${LIBDIR_LIBZIP}"
      LIBZIP_RPATH=" -Wl,-rpath,/usr/local/${LIBDIR_LIBZIP}"
      LIBZIP_PKG_CONFIG_PATH="/usr/local/${LIBDIR_LIBZIP}/pkgconfig:"
      echo "/usr/local/${LIBDIR_LIBZIP}" | tee /etc/ld.so.conf.d/libzip.conf
      ldconfig
      echo
      echo "ldconfig -p | grep libzip"
      ldconfig -p | grep libzip
      echo
    fi
  popd
}

# CentOS 6: PHP 7.4+ has no bundled libzip, and cmake3 3.6 is too old for LIBZIP_VER.
# Build the last libzip release it can configure under /opt, not /usr/local, so the
# argon2/sodium/libzip checks for PHP 7.2/7.3, which use the bundled libzip, don't change
libzip_install_centossix() {
  local ver='1.10.1' sha256='9669ae5dfe3ac5b3897536dc8466a874c8cf2c0e3b1fdd08d75b273884299363'
  local prefix="/opt/libzip-${ver}" tarball="libzip-${ver}.tar.gz" libdir='lib'
  [[ "$(uname -m)" != 'x86_64' ]] || libdir='lib64'
  if [[ ! -f "${prefix}/include/zip.h" || ! -f "${prefix}/${libdir}/libzip.so" ]]; then
    [ -f /usr/bin/cmake3 ] || yum -y install cmake3
    (
      cd "$DIR_TMP" || exit 1
      if ! echo "${sha256}  ${tarball}" | sha256sum -c --status - 2>/dev/null; then
        cecho "Download ${tarball} ..." $boldyellow
        rm -f "$tarball"
        wget --progress=bar "https://github.com/nih-at/libzip/releases/download/v${ver}/${tarball}" --tries=3 || exit 1
        echo "${sha256}  ${tarball}" | sha256sum -c - || exit 1
      fi
      rm -rf "libzip-${ver}"
      tar xzf "$tarball" && mkdir "libzip-${ver}/build" && cd "libzip-${ver}/build" || exit 1
      cmake3 .. \
      -DCMAKE_INSTALL_PREFIX="$prefix" \
      -DCMAKE_INSTALL_LIBDIR="$libdir" \
      -DCMAKE_C_FLAGS="-fPIC -O2 -fstack-protector -D_FORTIFY_SOURCE=2" \
      -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,relro,-z,now" \
      -DENABLE_GNUTLS=OFF -DENABLE_MBEDTLS=OFF -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF \
      -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF || exit 1
      make${MAKETHREADS} && make install
    ) || return 1
    [[ -f "${prefix}/include/zip.h" && -f "${prefix}/${libdir}/libzip.so" ]] || return 1
  fi
  export LIBZIP_CFLAGS="-I${prefix}/include"
  export LIBZIP_LIBS="-L${prefix}/${libdir} -lzip"
  LIBZIP_LD_PATH="${prefix}/${libdir}:"
  LIBZIP_RPATH=" -Wl,-rpath,${prefix}/${libdir}"
  LIBZIP_PKG_CONFIG_PATH="${prefix}/${libdir}/pkgconfig:"
}
