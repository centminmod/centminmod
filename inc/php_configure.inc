source "${BASH_SOURCE[0]%/*}/php_pgo_trainer.inc"
source "${BASH_SOURCE[0]%/*}/php_pgo_install_guard.inc"

#############################################################
# Function: check_openssl_shared_libraries
# Purpose: Auto-rebuild OpenSSL with shared libraries when
#          PHP_CUSTOMSSL_FORCE='y' and .so files are missing
# Required: PHP 8.3.26+ on CentOS 7 needs OpenSSL 1.1.0+
#############################################################
check_openssl_shared_libraries() {
    # Ensure custom_config.inc is loaded
    if [ -f "/etc/centminmod/custom_config.inc" ]; then
        source "/etc/centminmod/custom_config.inc"
    fi

    # Set default if not already set
    OPENSSL_CUSTOMPATH=${OPENSSL_CUSTOMPATH:-/opt/openssl}

    echo "========== OpenSSL Shared Library Check =========="
    echo "PHP_CUSTOMSSL_FORCE: '${PHP_CUSTOMSSL_FORCE}'"
    echo "OPENSSL_CUSTOMPATH: '${OPENSSL_CUSTOMPATH}'"

    if [[ "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
        echo "PHP_CUSTOMSSL_FORCE='y' detected - checking for OpenSSL shared libraries..."

        # Check for any .so files (not just exact version)
        if ! ls "${OPENSSL_CUSTOMPATH}"/lib*/libssl.so* >/dev/null 2>&1; then
            echo "----------------------------------------------------------------------"
            echo "OpenSSL shared libraries NOT found in ${OPENSSL_CUSTOMPATH}"
            echo "This is required for PHP 8.3.26+ on CentOS 7"
            echo "Triggering automatic OpenSSL rebuild with shared library support..."
            echo "----------------------------------------------------------------------"

            # Remove circular symlink before rebuild
            rm -f "${OPENSSL_CUSTOMPATH}/lib/lib64"

            # Force OpenSSL rebuild even if version matches
            # Required when switching from static to shared libraries
            export OPENSSL_FORCECOMPILE='y'

            # Save current directory before OpenSSL rebuild
            SAVED_PWD="$(pwd)"
            # installopenssl extracts OPENSSL_LINKFILE in DIR_TMP but does not download it
            if [[ ! -f "${DIR_TMP}/${OPENSSL_LINKFILE}" ]]; then
                openssldownload
            fi
            installopenssl
            # Restore directory after OpenSSL rebuild (installopenssl changes cwd)
            cd "${SAVED_PWD}"

            echo "----------------------------------------------------------------------"
            echo "OpenSSL rebuild complete - verifying shared libraries..."
            if ls "${OPENSSL_CUSTOMPATH}"/lib*/libssl.so* >/dev/null 2>&1; then
                ls -la "${OPENSSL_CUSTOMPATH}"/lib*/libssl.so* | head -5
                echo "✓ Shared libraries successfully created"
            else
                echo "✗ WARNING: Shared libraries still not found!"
                echo "Manual rebuild may be required: ./centmin.sh 4"
            fi
            echo "----------------------------------------------------------------------"
        else
            echo "✓ OpenSSL shared libraries found - skipping rebuild"
            ls -la "${OPENSSL_CUSTOMPATH}"/lib*/libssl.so* | head -3
        fi
    else
        echo "PHP_CUSTOMSSL_FORCE not set to 'y' - using default OpenSSL configuration"
    fi
    echo "=================================================="
}

# ------------------------------------------------------------------
# Function : php_customssl_openssl_ensure
# Purpose  : EL9/EL10 PHP 7.4/8.0 builds link the OpenSSL 1.1.1 in
#            OPENSSL_CUSTOMPATH (PHP_CUSTOMSSL), which only Nginx upgrades
#            otherwise build. Build it when it is missing or lacks the current
#            AlmaLinux security fix set, instead of PHP silently falling back
#            to the system OpenSSL 3 through pkg-config.
# ------------------------------------------------------------------
php_customssl_openssl_ensure() {
    local saved_pwd
    [[ "$PHP_CUSTOMSSL" = [yY] && "$PHP_CUSTOMSSL_FORCE" != [yY] ]] || return 0
    [[ "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] || return 0
    [[ "$PHPVER_ID" -ge '70400' && "$PHPVER_ID" -lt '80100' ]] || return 0
    [[ "$OPENSSL_VERSION" = 1.1.1* && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]] || return 0
    php_customssl_openssl_prev_ours=n php_customssl_openssl_building=n
    # a build killed during an earlier rebuild left a partial OpenSSL in place and the previous
    # one in .prev: put that back first
    if [[ ! -e "${OPENSSL_CUSTOMPATH}/lib/libssl.so.1.1" && -e "${OPENSSL_CUSTOMPATH}.prev/lib/libssl.so.1.1" ]]; then
        echo "restoring ${OPENSSL_CUSTOMPATH} from ${OPENSSL_CUSTOMPATH}.prev, left by an interrupted OpenSSL rebuild"
        rm -rf "$OPENSSL_CUSTOMPATH" && mv -f "${OPENSSL_CUSTOMPATH}.prev" "$OPENSSL_CUSTOMPATH" || return 1
    fi
    # a static-only build is rebuilt too: linked into php-fpm, its exported symbols would also
    # serve the system OpenSSL 3 libraries PHP loads
    if [[ -x "${OPENSSL_CUSTOMPATH}/bin/openssl" && -e "${OPENSSL_CUSTOMPATH}/lib/libssl.so.1.1" ]] && ! openssl_alma_patches_pending; then
        return 0
    fi
    echo "PHP ${PHPVER_ID} with PHP_CUSTOMSSL='y': building OpenSSL ${OPENSSL_VERSION} in ${OPENSSL_CUSTOMPATH}"
    # every PHP 7.4/8.0 build on the host, the primary and PHP-FPM slots, links this OpenSSL:
    # keep a copy, so a rebuild that fails, or exits part way, can be put back
    if [[ -e "${OPENSSL_CUSTOMPATH}/lib/libssl.so.1.1" ]]; then
        rm -rf "${OPENSSL_CUSTOMPATH}.prev" && cp -a "$OPENSSL_CUSTOMPATH" "${OPENSSL_CUSTOMPATH}.prev" || return 1
        # recovery only ever restores or drops a snapshot this build took
        php_customssl_openssl_prev_ours=y
    fi
    saved_pwd="$(pwd)"
    if [[ ! -f "${DIR_TMP}/${OPENSSL_LINKFILE}" ]]; then
        openssldownload
    fi
    # installopenssl builds OPENSSL_CUSTOMPATH only on its default branch, not the ones for Nginx
    # with system OpenSSL, quicTLS (/opt/openssl-quic) or AWS-LC (/opt/aws-lc-install), and skips
    # an installed version unless forced
    # installopenssl's status is its last command's, so only an unfinished rebuild is known bad
    php_customssl_openssl_building=y
    OPENSSL_SYSTEM_USE='n' NGINX_QUIC_SUPPORT='n' AWS_LC_SWITCH='n' ngver='' OPENSSL_FORCECOMPILE='y' installopenssl
    php_customssl_openssl_building=n
    cd "$saved_pwd" || return 1
    php_customssl_openssl_recover || return 1
    [[ -x "${OPENSSL_CUSTOMPATH}/bin/openssl" ]]
}

# Restore the OpenSSL snapshot php_customssl_openssl_ensure took when the rebuild did not
# finish or lacks libssl.so.1.1, else drop the snapshot. Returns 1 after a restore.
php_customssl_openssl_recover() {
    local prev="${OPENSSL_CUSTOMPATH:-/opt/openssl}.prev" php bad=''
    [[ "${php_customssl_openssl_prev_ours:-n}" = y && -d "$prev" ]] || return 0
    # a rebuild that has not finished (the build was interrupted) is never trusted over the snapshot
    if [[ "${php_customssl_openssl_building:-n}" != y && -x "${OPENSSL_CUSTOMPATH}/bin/openssl" && -e "${OPENSSL_CUSTOMPATH}/lib/libssl.so.1.1" ]]; then
        php_customssl_openssl_prev_ours=n
        # PHP 7.4/8.0 installs that run on this OpenSSL must still start: keep the snapshot if not
        for php in /usr/local/bin/php /usr/local/php[0-9][0-9]/bin/php; do
            [[ -x "$php" ]] && ldd "$php" 2>/dev/null | grep -qF "${OPENSSL_CUSTOMPATH}/lib/" || continue
            "$php" -n -v >/dev/null 2>&1 || bad+=" $php"
        done
        if [[ -n "$bad" ]]; then
            echo "WARNING:$bad no longer start after the OpenSSL rebuild in ${OPENSSL_CUSTOMPATH}; the previous build is kept in $prev"
            echo "WARNING: to go back to it: rm -rf ${OPENSSL_CUSTOMPATH} && mv $prev ${OPENSSL_CUSTOMPATH}"
        else
            rm -rf "$prev"
        fi
        return 0
    fi
    # restore first: the message may go to a log pipe that is already gone
    if rm -rf "$OPENSSL_CUSTOMPATH" && mv -f "$prev" "$OPENSSL_CUSTOMPATH"; then
        php_customssl_openssl_prev_ours=n
        echo "OpenSSL rebuild in ${OPENSSL_CUSTOMPATH} failed: restored the previous build"
    else
        echo "OpenSSL rebuild in ${OPENSSL_CUSTOMPATH} failed, and the previous build could not be restored from $prev"
    fi
    return 1
}

# ------------------------------------------------------------------
# Function : php_el7_zlib_ensure
# Purpose  : PHP 8.4+ configure needs zlib >= 1.2.11 (ext/zlib, gd, mysqlnd)
#            but CentOS 7 zlib-devel is 1.2.7. Build the NGINX_ZLIBVER zlib in
#            /opt/zlib_php and point PHP's zlib checks at it with an rpath, so
#            php-fpm loads that libz. The system zlib is left untouched.
# ------------------------------------------------------------------
php_el7_zlib_ensure() {
    local prefix='/opt/zlib_php' saved_pwd builddir pcver
    if [[ "$CENTOS_SEVEN" != '7' || "$PHPVER_ID" -lt '80400' ]]; then
        # drop the exports of a PHP 8.4+ build earlier in this run
        if [[ "$ZLIB_LIBS" = *"${prefix}/lib"* ]]; then
            unset ZLIB_CFLAGS ZLIB_LIBS
        fi
        return 0
    fi
    pcver=$(awk '/^Version:/ {print $2}' "${prefix}/lib/pkgconfig/zlib.pc" 2>/dev/null)
    if [[ "$pcver" != "$NGINX_ZLIBVER" || ! -e "${prefix}/lib/libz.so.1" ]]; then
        echo "PHP ${PHPVER_ID} on CentOS 7: building zlib ${NGINX_ZLIBVER} in ${prefix} (system zlib is too old)"
        saved_pwd="$(pwd)"
        builddir="${DIR_TMP}/zlib-php-build"
        nginxzlibtarball || return 1
        rm -rf "$builddir"
        mkdir -p "$builddir"
        if ! tar xzf "${DIR_TMP}/${NGX_ZLIBLINKFILE}" -C "$builddir" || ! cd "${builddir}/zlib-${NGINX_ZLIBVER}"; then
            cd "$saved_pwd"
            return 1
        fi
        # gnu99: under the GCC 4.8 default (gnu90) zlib 1.4 builds gzprintf() as an error stub
        if ! { CFLAGS='-O3 -std=gnu99' LDFLAGS='' ./configure --prefix="$prefix" && make${MAKETHREADS} && make install; }; then
            cd "$saved_pwd"
            return 1
        fi
        cd "$saved_pwd" || return 1
    fi
    export ZLIB_CFLAGS="-I${prefix}/include"
    export ZLIB_LIBS="-L${prefix}/lib -Wl,-rpath,${prefix}/lib -lz"
    echo "PHP zlib: ZLIB_CFLAGS='${ZLIB_CFLAGS}' ZLIB_LIBS='${ZLIB_LIBS}'"
}

# ------------------------------------------------------------------
# Function : check_libzip_openssl_dependency
# Purpose  : Detect libzip compiled against OpenSSL 1.0.2 on CentOS 7
#            and force rebuild with custom OpenSSL 1.1.1w
# ------------------------------------------------------------------
check_libzip_openssl_dependency() {
    if [[ "$CENTOS_SEVEN" = '7' && "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
        echo ""
        echo "========== libzip OpenSSL Dependency Check =========="

        if [ -f /usr/local/lib64/libzip.so ]; then
            echo "Checking libzip OpenSSL linkage..."
            if ldd /usr/local/lib64/libzip.so 2>/dev/null | grep -q "libcrypto.so.10"; then
                echo "----------------------------------------------------------------------"
                echo "⚠️  Detected libzip compiled against OpenSSL 1.0.2"
                echo "    libzip path: /usr/local/lib64/libzip.so"
                echo "    Dependency: libcrypto.so.10 (system OpenSSL 1.0.2)"
                echo ""
                echo "Forcing libzip rebuild with custom OpenSSL 1.1.1w"
                echo "Required to prevent symbol conflicts during PHP compilation"
                echo "----------------------------------------------------------------------"
                export LIBZIP_CUSTOMSSL_REBUILD='y'

                # Show current libzip version
                if command -v zipinfo >/dev/null 2>&1; then
                    echo "Current libzip version: $(zipinfo --version 2>&1 | head -1)"
                fi
            else
                echo "✓ libzip already using custom OpenSSL (no rebuild needed)"
                ldd /usr/local/lib64/libzip.so 2>/dev/null | grep -E "libssl|libcrypto"
            fi
        else
            echo "✓ No existing libzip installation found (will install fresh)"
        fi

        echo "=================================================="
    fi
}

# ------------------------------------------------------------------
# Function : compile_custom_curl
# Purpose  : Build & install cURL 8.24.0 (8.17.0 with OpenSSL 1.1.1 or older) in /opt/curl_php when
#            PHP_CUSTOM_CURL='y' is set.  Leaves system curl untouched.
# ------------------------------------------------------------------
compile_custom_curl() {
    local ORIG_DIR=$(pwd)
    local CURL_VER="8.24.0"
    # curl 8.18.0+ requires OpenSSL 3.0+, builds against OpenSSL 1.1.1 or older use this version
    local CURL_VER_OSSL11="8.17.0"
    local CURL_PREFIX="/opt/curl_php"
    local SRC_DIR="$DIR_TMP"
    local CURL_OSSL_VER CURL_SYS_OSSL3='n'

    if [[ "$CENTOS_NINE" -eq 9 ]] &&                               \
       ( [[ "$PHPVER_ID" -ge 70400 && "$PHPVER_ID" -lt 70500 ]] || \
         [[ "$PHPVER_ID" -ge 80000 && "$PHPVER_ID" -lt 80100 ]] ); then
        local PHP_CUSTOM_CURL='y'
    fi
    # CentOS 7 libcurl 7.29.0 is older than the libcurl 7.61.0 PHP 8.4+ requires
    if [[ "$CENTOS_SEVEN" -eq 7 && "$PHPVER_ID" -ge 80400 ]]; then
        local PHP_CUSTOM_CURL='y'
    fi

    [ "${PHP_CUSTOM_CURL}" = 'y' ] || return 0
    # curl's --with-openssl uses the OpenSSL pkg-config finds: system OpenSSL 1.0.2/1.1.1 on
    # EL7/EL8, and the OPENSSL_CUSTOMPATH OpenSSL whose PKG_CONFIG_PATH a PHP_CUSTOMSSL build
    # exports. When that is the shared OpenSSL 1.1.1 of EL9/EL10 PHP 7.4/8.0, curl uses the system
    # OpenSSL 3 instead: libssl.so.3 and libssl.so.1.1 have different sonames and symbol versions,
    # so both load in one php-fpm. A static OpenSSL linked into php-fpm would also answer
    # libcurl's OpenSSL 3 calls, so curl keeps PHP's OpenSSL then
    CURL_OSSL_VER=$(pkg-config --modversion openssl 2>/dev/null)
    if [[ "$CENTOS_NINE" -eq 9 || "$CENTOS_TEN" -eq 10 ]] && [[ "$CURL_OSSL_VER" = 1.* ]] && \
       [[ -e "${OPENSSL_CUSTOMPATH}/lib/libssl.so.1.1" ]] && \
       [[ "$(PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR=/usr/lib64/pkgconfig:/usr/share/pkgconfig pkg-config --modversion openssl 2>/dev/null)" = 3.* ]]; then
        CURL_SYS_OSSL3='y'
        CURL_OSSL_VER='3'
    elif [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq 8 || "$CURL_OSSL_VER" = 1.* ]]; then
        CURL_VER="$CURL_VER_OSSL11"
    fi
    local CURL_SRC_FILE="curl-${CURL_VER}.tar.xz"
    local CURL_SRC_URL="https://curl.se/download/${CURL_SRC_FILE}"
    echo ">>> PHP_CUSTOM_CURL=y – ensuring cURL ${CURL_VER} (OpenSSL ${CURL_OSSL_VER:-not found}, system OpenSSL 3: ${CURL_SYS_OSSL3})"

    # earlier EL9 PHP 7.4/8.0 curl builds installed this -devel rpm, which requires the exact
    # 1.1.1k-5.el9 compat-openssl11 runtime and so blocks that package's AlmaLinux updates
    if [[ "$CENTOS_NINE" -eq 9 ]] && rpm -q compat-openssl11-devel-1.1.1k-5.el9 &>/dev/null; then
        rpm -e compat-openssl11-devel-1.1.1k-5.el9 || return 1
    fi
    local CFLAGS LDFLAGS

    # env-vars for subsequent PHP build, set whether curl is rebuilt or reused below
    export CURL_CFLAGS="-I${CURL_PREFIX}/include"
    export CURL_LIBS="-L${CURL_PREFIX}/lib -Wl,-rpath,${CURL_PREFIX}/lib -lcurl"
    export CURL_SYSTEM_PREFIX="=${CURL_PREFIX}"
    export CURL_CONFIG="${CURL_PREFIX}/bin/curl-config"

    # curl's configure gets no --libdir, so it installs to ${CURL_PREFIX}/lib on every EL version;
    # PHP's configure reads libcurl.pc from here for its curl feature checks
    export CURL_PHP_PKG_CONFIG_PATH="${CURL_PREFIX}/lib/pkgconfig:"
    export CURL_PHP_LD_LIBRARY_PATH=":${CURL_PREFIX}/lib:"

    # fast-path if the same curl, built against the same OpenSSL major version, already exists
    # Force cURL rebuild on CentOS 7 with custom OpenSSL to avoid symbol conflicts
    # CentOS 7 system OpenSSL 1.0.2 vs custom OpenSSL 1.1.1w creates runtime conflicts
    if [[ "$CENTOS_SEVEN" = '7' && "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
        echo "----------------------------------------------------------------------"
        echo "Forcing cURL rebuild with custom OpenSSL on CentOS 7"
        echo "Required to avoid OpenSSL symbol conflicts (libssl.so.10 vs libssl.so.1.1)"
        echo "----------------------------------------------------------------------"
        # Continue to rebuild (skip the return 0 below)
    elif [[ -x "${CURL_PREFIX}/bin/curl" ]] && \
       "${CURL_PREFIX}/bin/curl" -V 2>/dev/null | \
       awk -v v="$CURL_VER" -v s=" OpenSSL/${CURL_OSSL_VER%%.*}." 'NR==1 {found = ($2 == v && index($0, s) > 0); exit} END {exit !found}'
    then
        echo "cURL ${CURL_VER} already present – skipping build."
        return 0
    fi

    mkdir -p "${SRC_DIR}" "${CURL_PREFIX}"
    [ -s "${SRC_DIR}/${CURL_SRC_FILE}" ] || \
        wget -qO "${SRC_DIR}/${CURL_SRC_FILE}" "${CURL_SRC_URL}" || { rm -f "${SRC_DIR}/${CURL_SRC_FILE}"; return 1; }

    rm -rf "${SRC_DIR}/curl-${CURL_VER}"
    tar -xf "${SRC_DIR}/${CURL_SRC_FILE}" -C "${SRC_DIR}" || { rm -f "${SRC_DIR}/${CURL_SRC_FILE}"; return 1; }
    cd "${SRC_DIR}/curl-${CURL_VER}" || return 1

    if [[ "$CENTOS_TEN" -eq '10' ]]; then
      PHP_CACERT_BUNDLE_PATH='/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem'
    else
      PHP_CACERT_BUNDLE_PATH='/etc/pki/tls/certs/ca-bundle.crt'
    fi

    # Disable libpsl on CentOS 7 to prevent ICU version conflicts
    # System libpsl links against ICU 50.2, conflicts with PHP intl ICU 62.2
    if [[ "$CENTOS_SEVEN" = '7' && "$PHP_CUSTOMSSL_FORCE" = [yY] && "$NEWLIBICU" = [yY] ]]; then
        CURL_LIBPSL_DISABLE='--without-libpsl'
        echo "----------------------------------------------------------------------"
        echo "Disabling libpsl in cURL to prevent ICU symbol conflicts"
        echo "System libpsl → ICU 50.2, PHP intl → ICU 62.2"
        echo "Public Suffix List cookie validation will be unavailable"
        echo "----------------------------------------------------------------------"
    else
        CURL_LIBPSL_DISABLE=''
    fi

    # the exported PKG_CONFIG_PATH points at PHP's own OpenSSL, which curl's --with-openssl would
    # find before the system OpenSSL 3; PHP's configure still needs it, so drop it for curl only
    local CURL_PKG_CONFIG_PATH="$PKG_CONFIG_PATH"
    [[ "$CURL_SYS_OSSL3" = 'y' ]] && CURL_PKG_CONFIG_PATH=''
    PKG_CONFIG_PATH="$CURL_PKG_CONFIG_PATH" ./configure \
        --prefix="${CURL_PREFIX}" \
        --disable-static \
        --disable-ldap \
        --disable-ldaps \
        ${CURL_LIBPSL_DISABLE} \
        --with-openssl \
        --with-ca-bundle=${PHP_CACERT_BUNDLE_PATH} \
        || { echo "Configure failed"; cd "${ORIG_DIR}"; return 1; }

    make${MAKETHREADS_PHP} && make install || { echo "Build/install failed"; cd "${ORIG_DIR}"; return 1; }

    echo "Custom cURL ${CURL_VER} installed – PHP will use --with-curl=${CURL_PREFIX}"
    cd "${ORIG_DIR}"
}

# ------------------------------------------------------------------
# Function : libtidy_centos7_install
# Purpose  : Install libtidy 5.8.0 from source for CentOS 7 + PHP 8.3+
#            compatibility. CentOS 7 system libtidy is too old and lacks
#            TidyInternalCategory symbol required by PHP 8.3+.
# ------------------------------------------------------------------
libtidy_centos7_install() {
  echo "Installing libtidy 5.8.0 from source for CentOS 7 + PHP 8.3+"
  
  # Remove old libtidy if present
  yum remove -y libtidy libtidy-devel
   
  # Save current directory
  CURRENT_DIR=$(pwd)
  
  # Download and build libtidy 5.8.0
  cd "$DIR_TMP"
  if [ ! -f tidy-html5-5.8.0.tar.gz ]; then
    echo "Downloading libtidy 5.8.0 source..."
    wget -4 https://github.com/htacg/tidy-html5/archive/5.8.0.tar.gz -O tidy-html5-5.8.0.tar.gz
    ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
      echo "Error: Failed to download libtidy 5.8.0 source"
      cd "$CURRENT_DIR"
      return 1
    fi
  fi
  
  # Extract and build
  tar -xzf tidy-html5-5.8.0.tar.gz
  cd tidy-html5-5.8.0/build/cmake
  
  # Configure build
  cmake3 ../.. -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local
  ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
    echo "Error: libtidy cmake configuration failed"
    cd "$CURRENT_DIR"
    return 1
  fi
  
  # Build with parallel jobs
  make -j$(nproc)
  ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
    echo "Error: libtidy compilation failed"
    cd "$CURRENT_DIR"
    return 1
  fi
  
  # Install
  make install
  ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
    echo "Error: libtidy installation failed"
    cd "$CURRENT_DIR"
    return 1
  fi
  
  # Update library cache
  echo "/usr/local/lib" > /etc/ld.so.conf.d/libtidy.conf
  ldconfig
  
  # Verify installation
  if [ -f /usr/local/bin/tidy ]; then
    echo "libtidy 5.8.0 installation verification:"
    /usr/local/bin/tidy -version
    echo "libtidy 5.8.0 installed successfully for CentOS 7"
    rm -rf "${DIR_TMP}/tidy-html5-5.8.0.tar.gz"
  else
    echo "Error: libtidy binary not found after installation"
    cd "$CURRENT_DIR"
    return 1
  fi
  
  # Return to original directory
  cd "$CURRENT_DIR"
  return 0
}

enable_php_debug_steps() {
  CORE_BACKUP_DIR=/etc/centminmod/debug-backup
  CORE_PATTERN_BAK=${CORE_BACKUP_DIR}/core_pattern
  SUID_BAK=${CORE_BACKUP_DIR}/suid_dumpable

  # PHP slot builds keep only the debug compiler flags: the GDB, systemd and kernel
  # core dump settings below belong to the primary PHP-FPM
  if [[ -n "${CMM_PHP_SLOT:-}" ]]; then
    if [[ "$PHPDEBUGMODE" = [yY] ]]; then
      PHP_EXTRA_CFLAGS='-g3 -O0 -fno-omit-frame-pointer'
      export CFLAGS="${CFLAGS:+$CFLAGS }$PHP_EXTRA_CFLAGS"
      export CXXFLAGS="${CXXFLAGS:+$CXXFLAGS }$PHP_EXTRA_CFLAGS"
      echo "PHPDEBUGMODE: Extra debug flags enabled:  $PHP_EXTRA_CFLAGS"
    fi
    return 0
  fi

  if [[ "$PHPDEBUGMODE" = [yY] ]]; then
    # ------------------------------------------------------------------ #
    # 0.  ensure GDB + relax its “safe‑path” guard                        #
    # ------------------------------------------------------------------ #
    if ! command -v gdb &>/dev/null; then
      $YUMDNFBIN -q -y install gdb
    fi

    # let GDB auto‑load helper libs such as libthread_db.so.1
    GDBRC_DIR="${HOME:-/root}/.config/gdb"
    GDBRC_FILE="${GDBRC_DIR}/gdbinit"
    mkdir -p "$GDBRC_DIR"
    grep -qx 'set auto-load safe-path /' "$GDBRC_FILE" 2>/dev/null \
      || echo 'set auto-load safe-path /' >> "$GDBRC_FILE"

    ######################## 1. compiler flags ############################
    PHP_EXTRA_CFLAGS='-g3 -O0 -fno-omit-frame-pointer'
    export CFLAGS="${CFLAGS:+$CFLAGS }$PHP_EXTRA_CFLAGS"
    export CXXFLAGS="${CXXFLAGS:+$CXXFLAGS }$PHP_EXTRA_CFLAGS"
    echo "PHPDEBUGMODE: Extra debug flags enabled:  $PHP_EXTRA_CFLAGS"
    echo

    ######################## 2. systemd drop‑in ###########################
    echo "PHPDEBUGMODE: installing systemd coredump drop‑in"
    install -d /etc/systemd/system/php-fpm.service.d
    cat >/etc/systemd/system/php-fpm.service.d/10-coredump.conf <<'EOF'
[Service]
LimitCORE=infinity
WorkingDirectory=/usr/local/sbin
PrivateTmp=false
EOF
    # applied by the php-fpm restart after the build; restarting the old
    # binary here, after a library update, can leave php-fpm down
    systemctl daemon-reload >/dev/null 2>&1

    ######################## 3. kernel tunables ###########################
    install -d "${CORE_BACKUP_DIR}"
    SYSCTL_DBG=/etc/sysctl.d/99-phpdebug.conf
    [[ -f $CORE_PATTERN_BAK ]] || cat /proc/sys/kernel/core_pattern >"$CORE_PATTERN_BAK"
    [[ -f $SUID_BAK         ]] || cat /proc/sys/fs/suid_dumpable  >"$SUID_BAK"

    echo "PHPDEBUGMODE: persisting core‑dump sysctls"
    cat >"$SYSCTL_DBG" <<EOF
# written by enable_php_debug_steps()
kernel.core_pattern=/tmp/core-%e-%p-%t
fs.suid_dumpable=1
EOF
    sysctl --load "$SYSCTL_DBG"
    echo
  else
    echo "PHPDEBUGMODE: disabled – reverting tweaks"

    ###################### restore kernel settings ########################
    if [[ -f $CORE_PATTERN_BAK ]]; then
      cat "$CORE_PATTERN_BAK" | tee /proc/sys/kernel/core_pattern >/dev/null
      rm -f "$CORE_PATTERN_BAK"
    fi

    if [[ -f $SUID_BAK ]]; then
      ORIGINAL_SUID=$(<"$SUID_BAK")
      sysctl -q -w fs.suid_dumpable="$ORIGINAL_SUID"
      rm -f "$SUID_BAK"
    fi
    rmdir --ignore-fail-on-non-empty "${CORE_BACKUP_DIR}" 2>/dev/null

    # -------- remove the sysctl override ----------
    SYSCTL_DBG=/etc/sysctl.d/99-phpdebug.conf
    if [[ -f $SYSCTL_DBG ]]; then
      rm -f "$SYSCTL_DBG"
      # reload to make the *old* values effective again
      systemctl restart systemd-sysctl.service >/dev/null 2>&1 || sysctl --system
    fi

    ###################### remove systemd drop‑in ########################
    # applied by the php-fpm restart after the build, not mid-configure
    if [[ -f /etc/systemd/system/php-fpm.service.d/10-coredump.conf ]]; then
      rm -f /etc/systemd/system/php-fpm.service.d/10-coredump.conf
      systemctl daemon-reload >/dev/null 2>&1
    fi

    ###################### optional core cleanup #########################
    if [[ "${PHP_CLEAN_COREDUMPS:-n}" = [yY] ]]; then
      echo "PHPDEBUGMODE: deleting stale core files in /tmp"
      find /tmp -maxdepth 1 -type f -name 'core-*' -delete
    fi
  fi
}

php_imagemagick_seven_detected_libzip() {
  # if PHP_IMAGEMAGICK_SEVEN_USE_REMI_LIBZIP='y' use remi-libzip otherwise
  # source compile libzip for PHP 8.1+
  if [[ "$PHP_IMAGEMAGICK_SEVEN_USE_REMI_LIBZIP" = [yY] ]]; then
    if ! rpm -qa | grep -qw remi-libzip-devel; then
      $YUMDNFBIN -y install remi-libzip-devel --enablerepo=remi
    fi
    export LIBZIP_CFLAGS='-I/opt/remi/libzip/include'
    export LIBZIP_LIBS="-L/opt/remi/libzip/lib64 -lzip"
    echo "remi libzip"
    LIBZIP_OPT=' --with-libzip=/opt/remi/libzip/lib64'
    LIBZIP_LD_PATH="/opt/remi/libzip/lib64:"
    LIBZIP_RPATH=' -Wl,-rpath,/opt/remi/libzip/lib64'
    LIBZIP_PKG_CONFIG_PATH="/opt/remi/libzip/lib64/pkgconfig:"
    libzip_remove
    if [[ -z "${CMM_PHP_SLOT:-}" && -f /etc/ld.so.conf.d/libzip.conf ]]; then
      rm -f /etc/ld.so.conf.d/libzip.conf
      ldconfig
    fi
  else
    # remove both system libzip and remi libzip for source compiled version
    # a PHP slot build never erases libzip packages the primary PHP may link
    if [[ -z "${CMM_PHP_SLOT:-}" ]] && rpm libzip-devel -qa | grep -qw libzip-devel; then
      rpm -e libzip libzip-devel
      ldconfig
    fi
    if [[ -z "${CMM_PHP_SLOT:-}" ]] && rpm -qa | grep -qw remi-libzip-devel; then
      $YUMDNFBIN -y remove remi-libzip remi-libzip-devel --enablerepo=remi
      ldconfig
    fi
    PHP_LIBZIP='y'
    # LIBZIP_RPATH=' -Wl,-rpath,/usr/lib64'
    # LIBZIP_PKG_CONFIG_PATH="/usr/lib64/pkgconfig:"
    # LIBZIP_OPT=' --with-libzip=/usr/lib64'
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

      # Try RPM installation first for EL10 (if PHP_USE_CUSTOM_RPMS enabled)
      if [[ "$CENTOS_TEN" -eq '10' ]] && [[ "${PHP_USE_CUSTOM_RPMS:-auto}" != 'n' ]]; then
        if install_libzip_rpm "10"; then
          echo "libzip RPM installation successful, skipping source compilation"
        else
          echo "libzip RPM installation failed, falling back to source compilation"
          libzip_install
        fi
      else
        # Non-EL10 or RPM disabled: use source compilation
        libzip_install
      fi
    fi
  fi
}

# PHP-FPM may restart after make install publishes the binary.
# Strip a private copy so a running executable does not block stripping.
strip_php_binary() {
    local strip_target strip_tmp strip_status
    strip_target=$(readlink -f -- "$1") || return $?
    [[ -f "$strip_target" ]] || return 1
    strip_tmp=$(mktemp "${strip_target}.strip.XXXXXX") || return $?
    cp --preserve=all -- "$strip_target" "$strip_tmp" &&
        strip -s "$strip_tmp" &&
        mv -f -- "$strip_tmp" "$strip_target"
    strip_status=$?
    if [[ "$strip_status" -ne 0 ]]; then
        rm -f -- "$strip_tmp"
    fi
    return "$strip_status"
}

strip_php_extensions() {
    local strip_php_ext_dir strip_status=0 so_files so_file
    strip_php_ext_dir=$("${CMM_PHP_CONFIG:-php-config}" --extension-dir) || return $?
    [[ "$strip_php_ext_dir" = /* && ! "$strip_php_ext_dir" =~ ^/+$ && "$strip_php_ext_dir" != *$'\n'* ]] || return 1
    # A fresh PHP 8.5 build can have no shared extensions to install.
    [[ -e "$strip_php_ext_dir" || -L "$strip_php_ext_dir" ]] || return 0
    [[ -d "$strip_php_ext_dir" ]] || return 1
    echo "Stripping PHP Extensions in $strip_php_ext_dir"
    echo "before stripping"
    ls -lAhrt "$strip_php_ext_dir"
    echo
    # Strip private copies and rename them into place: stripping in place
    # rewrote files a running php-fpm had loaded, crashing its children until
    # a restart. Renamed files leave those mappings intact, so no restart.
    so_files=$(find "$strip_php_ext_dir" -type f -name "*.so") || strip_status=$?
    while IFS= read -r so_file; do
        [[ -n "$so_file" ]] || continue
        strip_php_binary "$so_file" || strip_status=$?
    done <<< "$so_files"
    if [[ "$strip_status" -ne 0 ]]; then
        echo "ERROR: PHP extension stripping failed (status $strip_status)." >&2
    fi
    echo "after stripping"
    ls -lAhrt "$strip_php_ext_dir"
    echo
    return "$strip_status"
}

checksec_phpext() {
  if [[ ! -f /usr/local/bin/checksec && ! -f /usr/bin/checksec ]]; then
    echo
    $YUMDNFBIN -y install checksec
    echo
  fi
  checksec_phpext_dir=$(php-config --extension-dir)
  find $checksec_phpext_dir -name "*.so" | while read slib; do
    if [ -f "${slib}" ]; then
      checksec file "${slib}" --output json 2>/dev/null | jq -r
    fi
  done
  if [ -f /usr/local/lib/libpcre.so ]; then
    checksec file /usr/local/lib/libpcre.so --output json 2>/dev/null | jq -r
  fi
}

max_spawn_rate_check() {
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ ! "$(grep 'pm.max_spawn_rate' /usr/local/etc/php-fpm.conf)" ]] && [[ "$PHPMVER" = '8.1' && "$INITIALINSTALL" = [yY] ]]; then  
    if [[ "$FPM_MAX_SPAWN_RATE" -ge '32' && -f /usr/local/etc/php-fpm.conf ]]; then
      echo
      echo "adjust PHP 8.1.x pm.max_spawn_rate for /usr/local/etc/php-fpm.conf"
      sed -i "s|^pm.max_children|pm.max_spawn_rate = $FPM_MAX_SPAWN_RATE\npm.max_children|" /usr/local/etc/php-fpm.conf
      grep 'pm.max_spawn_rate' /usr/local/etc/php-fpm.conf
      echo
    fi
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ ! "$(grep 'pm.max_spawn_rate' /usr/local/etc/php-fpm.conf)" ]] && [[ "$PHPMUVER" = '8.1' && "$INITIALINSTALL" != [yY] ]]; then  
    if [[ "$FPM_MAX_SPAWN_RATE" -ge '32' && -f /usr/local/etc/php-fpm.conf ]]; then
      echo
      echo "adjust PHP 8.1.x pm.max_spawn_rate for /usr/local/etc/php-fpm.conf"
      sed -i "s|^pm.max_children|pm.max_spawn_rate = $FPM_MAX_SPAWN_RATE\npm.max_children|" /usr/local/etc/php-fpm.conf
      grep 'pm.max_spawn_rate' /usr/local/etc/php-fpm.conf
      echo
    fi
  elif [[ ("$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10') && "$INITIALINSTALL" != [yY] ]] && [[ "$(grep 'pm.max_spawn_rate' /usr/local/etc/php-fpm.conf)" ]] && [[ "$PHPMUVER" = '5.6' || "$PHPMUVER" = '7.0' || "$PHPMUVER" = '7.1' || "$PHPMUVER" = '7.2' || "$PHPMUVER" = '7.3' || "$PHPMUVER" = '7.4' || "$PHPMUVER" = '8.0' ]]; then 
    echo
    echo "remove unsupported pm.max_spawn_rate from /usr/local/etc/php-fpm.conf"
    sed -i "/pm.max_spawn_rate/d" /usr/local/etc/php-fpm.conf
    grep 'pm.max_spawn_rate' /usr/local/etc/php-fpm.conf
    echo
  fi
}

pgo_version_edit() {
  if [[ "$PHP_PGO_APPEND_LABEL" = [yY] ]]; then
    echo "---------------------------"
    echo "PGO binary labelling"
    echo "---------------------------"
    if [[ "$PHP_PGO" = [yY] ]]; then
      # modifying php -v command to add PGO indicator
      # allowing end users to easily see if PHP-FPM
      # was built with PGO or not
      if [ -f ../sapi/cgi/cgi_main.c ]; then
        echo "append PGO label to php-cgi binary version"
        sed -i 's|PHP %s (%s) (built: %s %s)|PHP %s (%s) (built: %s %s) PGO|g' ../sapi/cgi/cgi_main.c
      else
        echo "../sapi/cgi/cgi_main.c not found"
        pwd
        ls -lah ../sapi/cgi/cgi_main.c
      fi
      if [ -f ../sapi/cli/php_cli.c ]; then
        echo "append PGO label to php cli binary version"
        sed -i 's|PHP %s (%s) (built: %s %s)|PHP %s (%s) (built: %s %s) PGO|g' ../sapi/cli/php_cli.c
      else
        echo "../sapi/cli/php_cli.c not found"
        pwd
        ls -lah ../sapi/cli/php_cli.c
      fi
      if [ -f ../sapi/fpm/fpm/fpm_main.c ]; then
        echo "append PGO label to php-fpm binary version"
        sed -i 's|PHP %s (%s) (built: %s %s)|PHP %s (%s) (built: %s %s) PGO|g' ../sapi/fpm/fpm/fpm_main.c
      else
        echo "../sapi/fpm/fpm/fpm_main.c not found"
        pwd
        ls -lah ../sapi/fpm/fpm/fpm_main.c
      fi
    else
      if [ -f ../sapi/cgi/cgi_main.c ]; then
        echo "remove PGO label to php-cgi binary version"
        sed -i 's|PHP %s (%s) (built: %s %s) PGO|PHP %s (%s) (built: %s %s)|g' ../sapi/cgi/cgi_main.c
      else
        echo "../sapi/cgi/cgi_main.c not found"
        pwd
        ls -lah ../sapi/cgi/cgi_main.c
      fi
      if [ -f ../sapi/cli/php_cli.c ]; then
        echo "remove PGO label to php cli binary version"
        sed -i 's|PHP %s (%s) (built: %s %s) PGO|PHP %s (%s) (built: %s %s)|g' ../sapi/cli/php_cli.c
      else
        echo "../sapi/cli/php_cli.c not found"
        pwd
        ls -lah ../sapi/cli/php_cli.c
      fi
      if [ -f ../sapi/fpm/fpm/fpm_main.c ]; then
        echo "remove PGO label to php-fpm binary version"
        sed -i 's|PHP %s (%s) (built: %s %s) PGO|PHP %s (%s) (built: %s %s)|g' ../sapi/fpm/fpm/fpm_main.c
      else
        echo "../sapi/fpm/fpm/fpm_main.c not found"
        pwd
        ls -lah ../sapi/fpm/fpm/fpm_main.c
      fi
    fi
    echo
  fi
}

php_pcrejit_stacksize() {
  if [[ "$PHP_PCREJIT_STACKSIZE_ADJUST" = [yY] ]]; then
    pushd ../
    get_php_pcrejit_stacksize=$(awk '/#define PCRE_JIT_STACK_MAX_SIZE/ {print $3}' ext/pcre/php_pcre.c | sed -e 's|(||g')
    echo "existing PHP PCRE_JIT_STACK_MAX_SIZE = $get_php_pcrejit_stacksize * 1024"
    if [[ "$get_php_pcrejit_stacksize" -eq '64' || "$get_php_pcrejit_stacksize" -eq '192' || "$get_php_pcrejit_stacksize" -eq '256' ]] && [ -f ext/pcre/php_pcre.c ]; then
      # only change if php 7.2 (64) or 7.3 (192) or 7.4 (256) defaults are for 
      # PHP 7+ PCRE JIT when pcre.jit=1 enabled https://www.php.net/manual/en/pcre.configuration.php
        grep -w 'PCRE_JIT_STACK_MAX_SIZE' ext/pcre/php_pcre.c
        echo
        sed -i "s|#define PCRE_JIT_STACK_MAX_SIZE .*|#define PCRE_JIT_STACK_MAX_SIZE ($PHP_PCREJIT_STACKSIZE * 1024)|" ext/pcre/php_pcre.c
        echo
        grep -w 'PCRE_JIT_STACK_MAX_SIZE' ext/pcre/php_pcre.c
        echo
    fi
    popd
  fi
}

pgophpbench() {
  # https://openbenchmarking.org/test/pts/phpbench-1.1.1
  echo
  echo "PGO phpbench setup start"
  rm -rf "${DIR_TMP}/phpbench"
  mkdir -p "${DIR_TMP}/phpbench" /opt/phpbench
  wget${ipv_forceopt_wget} -O "${DIR_TMP}/phpbench/phpbench-0.8.1.zip" https://github.com/centminmod/centminmod-php71/raw/master/scripts/phpbench-0.8.1.zip
  wget${ipv_forceopt_wget} -O /opt/phpbench/detailed_benchmark.php https://github.com/centminmod/centminmod-php71/raw/master/scripts/detailed_benchmark.php
  pushd "${DIR_TMP}/phpbench"
  unzip phpbench-0.8.1.zip
  # \cp -af tests /opt/phpbench/tests
  popd
  echo "PGO phpbench setup end"
  echo
}

oniguruma_check() {
  if [[ "$(rpm -qa oniguruma5 oniguruma5-devel | wc -l)" -eq '2' ]]; then
    echo
    echo "swap oniguruma5 oniguruma5php"
    echo
    $YUMDNFBIN -y swap oniguruma5 oniguruma5php --enablerepo=remi
    echo
    echo "swap oniguruma5-devel oniguruma5php-devel"
    echo
    $YUMDNFBIN -y swap oniguruma5-devel oniguruma5php-devel --enablerepo=remi
  fi
  if [[ "$(rpm -qa oniguruma5php oniguruma5php-devel | wc -l)" -lt '2' ]]; then
    echo
    echo "install oniguruma5php oniguruma5php-devel"
    echo
    $YUMDNFBIN -y install oniguruma5php oniguruma5php-devel --enablerepo=remi
    oni_err=$?
    echo "oni_err=$oni_err"
    if [ ! -f /usr/include/oniggnu.h ]; then
      yum clean all
      $YUMDNFBIN -y install oniguruma5php oniguruma5php-devel --enablerepo=remi
      oni_err=$?
      echo "oni_err=$oni_err"
    fi
  fi
  if [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
    echo "export ONIG_CFLAGS='-I/usr/include'"
    export ONIG_CFLAGS="-I/usr/include"
    echo "export ONIG_LIBS='-L/usr/lib64 -lonig'"
    export ONIG_LIBS="-L/usr/lib64 -lonig"
    echo
    echo "ls -lAh /usr/include | grep onig"
    ls -lAh /usr/include | grep onig
    echo
    echo "ls -lAh /usr/lib64 | grep onig"
    ls -lAh /usr/lib64 | grep onig
    echo
  fi
}

function funct_phpconfigure {
CMM_PHP_OPT_PAIR_READY=n
CMM_PHP_BOLT_FLAGS=n
# set locale temporarily to english
# for php compile due to some non-english
# locale compilation issues i.e. Turkish 
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8

# debugging
# echo "CM_INSTALLDIR=${CM_INSTALLDIR}"
# exit

if [ -f "${CM_INSTALLDIR}/inc/custom_config.inc" ]; then
  if [ -f /usr/bin/dos2unix ]; then
    dos2unix -q "inc/custom_config.inc"
  fi
    source "inc/custom_config.inc"
    if [ -d "${CENTMINLOGDIR}" ]; then
        cat "inc/custom_config.inc" > "${CENTMINLOGDIR}/inc-custom-config-settings_${DT}.log"
    fi
fi

if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
    # default is at /etc/centminmod/custom_config.inc
  if [ -f /usr/bin/dos2unix ]; then
    dos2unix -q "${CONFIGSCANBASE}/custom_config.inc"
  fi
    source "${CONFIGSCANBASE}/custom_config.inc"
    if [ -d "${CENTMINLOGDIR}" ]; then
        cat "${CONFIGSCANBASE}/custom_config.inc" > "${CENTMINLOGDIR}/etc-centminmod-custom-config-settings_${DT}.log"
    fi
fi

if [ -f "${CM_INSTALLDIR}/inc/z_custom.inc" ]; then
  if [ -f /usr/bin/dos2unix ]; then
    dos2unix -q "${CM_INSTALLDIR}/inc/z_custom.inc"
  fi
    source "${CM_INSTALLDIR}/inc/z_custom.inc"
    if [ -d "${CENTMINLOGDIR}" ]; then
        cat "${CM_INSTALLDIR}/inc/z_custom.inc" > "${CENTMINLOGDIR}/inc-zcustom-config-settings_${DT}.log"
    fi
fi

#########################################################
# Ensure mold linker is installed for PHP compilation if PHP_LDMOLD='y'
# For CENTOS_TEN=10, install mold via yum if not already present
# Provides 30-50 seconds faster linking during PHP compilation
#########################################################
if [[ "$PHP_LDMOLD" = [yY] ]]; then
  if [[ "$CENTOS_TEN" = '10' && "$(uname -m)" = 'x86_64' ]] && [[ ! -f /usr/bin/mold ]]; then
    echo "Installing mold linker for PHP-FPM compilation..."
    yum -y install mold
  elif [[ "$CENTOS_NINE" = '9' && "$(uname -m)" = 'x86_64' ]] && [[ ! -f /usr/bin/mold ]]; then
    echo "Installing mold linker for PHP-FPM compilation..."
    yum -y install mold
  elif [[ "$CENTOS_EIGHT" = '8' && "$(uname -m)" = 'x86_64' ]] && [[ ! -f /usr/bin/mold ]]; then
    echo "Installing mold linker for PHP-FPM compilation..."
    yum -y install mold
  fi
fi

fpmconfdir

# if [[ "$PHP_GD_AVIF" = [yY] ]]; then
#   $YUMDNFBIN -y remove libavif libavif-devel
#   pushd $DIR_TMP
#   wget https://github.com/AOMediaCodec/libavif/archive/refs/tags/v1.1.1.tar.gz
#   popd
# fi

# Keep an explicitly requested conservative PHP PGO compiler.
local php_pgo_target="${PHPMUVER:-$PHPMVER}"
if [[ "$DEVTOOLSETFIFTTEEN" != [yY] ]] || {
  [[ "$PHP_PGO_FALLBACK_GCC11" = [yY] && "$PHP_PGO" = [yY] ]] &&
  [[ "$php_pgo_target" = 7.4 || "$php_pgo_target" = 8.[01] || ( "$CENTOS_EIGHT" = 8 && "$php_pgo_target" = 7.[0-3] ) ]]
}; then
# switch el8 OSes to GCC 11 for compile routines
if [[ "$CENTOS_EIGHT" -eq '8' && "$CENTOSVER_NUMERIC" -ge '89' ]]; then
  DEVTOOLSETTEN='n'
  DEVTOOLSETELEVEN='n'
  # Issue #4 Fix: GCC 11 ultra-conservative fallback for PHP <=8.1 (highest priority)
  if [[ "$PHP_PGO_FALLBACK_GCC11" = [yY] && "$PHP_PGO" = [yY] ]] && [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' ]]; then
    DEVTOOLSETELEVEN='y'
    DEVTOOLSETTWELVE='n'
    DEVTOOLSETTHIRTEEN='n'
    DEVTOOLSETFOURTEEN='n'
    DEVTOOLSETFIFTTEEN='n'
  elif [[ "$PHP_PGO_FALLBACK_GCC" = [yY] && "$PHP_PGO" = [yY] ]] && [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPMVER" = '8.6' || "$PHPMUVER" = '8.6' ]]; then
    DEVTOOLSETTWELVE='y'
    DEVTOOLSETTHIRTEEN='n'
    DEVTOOLSETFOURTEEN='n'
    DEVTOOLSETFIFTTEEN='n'
  else
    DEVTOOLSETTWELVE='n'
    DEVTOOLSETTHIRTEEN='y'
    DEVTOOLSETFOURTEEN='n'
    DEVTOOLSETFIFTTEEN='n'
  fi
elif [[ "$CENTOS_EIGHT" -eq '8' && "$CENTOSVER_NUMERIC" -ge '87' ]]; then
  DEVTOOLSETTEN='n'
  DEVTOOLSETELEVEN='n'
  DEVTOOLSETTWELVE='y'
  DEVTOOLSETTHIRTEEN='n'
  DEVTOOLSETFOURTEEN='n'
  DEVTOOLSETFIFTTEEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  DEVTOOLSETTEN='n'
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTWELVE='n'
  DEVTOOLSETTHIRTEEN='n'
  DEVTOOLSETFOURTEEN='n'
  DEVTOOLSETFIFTTEEN='n'
fi

# el9 GCC
if [[ "$CENTOS_NINE" -eq '9' && "$CENTOSVER_NUMERIC" -ge '93' ]]; then
  DEVTOOLSETTEN='n'
  DEVTOOLSETELEVEN='n'
  # Issue #4 Fix: GCC 11 ultra-conservative fallback for PHP <=8.1 (highest priority)
  if [[ "$PHP_PGO_FALLBACK_GCC11" = [yY] && "$PHP_PGO" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' ]]; then
    DEVTOOLSETELEVEN='y'
    DEVTOOLSETTWELVE='n'
    DEVTOOLSETTHIRTEEN='n'
    DEVTOOLSETFOURTEEN='n'
    DEVTOOLSETFIFTTEEN='n'
  elif [[ "$PHP_PGO_FALLBACK_GCC" = [yY] && "$PHP_PGO" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPMVER" = '8.6' || "$PHPMUVER" = '8.6' ]]; then
    DEVTOOLSETTWELVE='y'
    DEVTOOLSETTHIRTEEN='n'
    DEVTOOLSETFOURTEEN='n'
    DEVTOOLSETFIFTTEEN='n'
  else
    DEVTOOLSETTWELVE='n'
    DEVTOOLSETTHIRTEEN='y'
    DEVTOOLSETFOURTEEN='n'
    DEVTOOLSETFIFTTEEN='n'
  fi
elif [[ "$CENTOS_NINE" -eq '9' && "$CENTOSVER_NUMERIC" -ge '91' ]]; then
  DEVTOOLSETTEN='n'
  DEVTOOLSETELEVEN='n'
  DEVTOOLSETTWELVE='y'
  DEVTOOLSETTHIRTEEN='n'
  DEVTOOLSETFOURTEEN='n'
  DEVTOOLSETFIFTTEEN='n'
elif [[ "$CENTOS_NINE" -eq '9' ]]; then
  # el9 already defaults to GCC 11
  DEVTOOLSETTEN='n'
  DEVTOOLSETELEVEN='n'
  DEVTOOLSETTWELVE='n'
  DEVTOOLSETTHIRTEEN='n'
  DEVTOOLSETFOURTEEN='n'
  DEVTOOLSETFIFTTEEN='n'
fi

# el10 GCC
if [[ "$CENTOS_TEN" -eq '10' && "$CENTOSVER_NUMERIC" -ge '100' ]]; then
  DEVTOOLSETTEN='n'
  DEVTOOLSETELEVEN='n'
  # Issue #4 Fix: GCC 11 ultra-conservative fallback for PHP <=8.1 (highest priority)
  if [[ "$PHP_PGO_FALLBACK_GCC11" = [yY] && "$PHP_PGO" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' ]]; then
    DEVTOOLSETELEVEN='y'
    DEVTOOLSETTWELVE='n'
    DEVTOOLSETTHIRTEEN='n'
    DEVTOOLSETFOURTEEN='n'
    DEVTOOLSETFIFTTEEN='n'
  elif [[ "$PHP_PGO_FALLBACK_GCC" = [yY] && "$PHP_PGO" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPMVER" = '8.6' || "$PHPMUVER" = '8.6' ]]; then
    # CRITICAL FIX: Use GCC 12 fallback to avoid GCC 14.2.1 SSA corruption bug
    DEVTOOLSETTWELVE='y'
    DEVTOOLSETTHIRTEEN='n'
    DEVTOOLSETFOURTEEN='n'
    DEVTOOLSETFIFTTEEN='n'
  else
    DEVTOOLSETTWELVE='n'
    DEVTOOLSETTHIRTEEN='n'
    DEVTOOLSETFOURTEEN='y'
    DEVTOOLSETFIFTTEEN='n'
  fi
fi

fi

#############################################################################
# PHP PGO: GCC Runtime Verification Functions (Issue #3 Fix)
#############################################################################

check_gcc_toolset_packages() {
    local expected_gcc_major="$1"
    local toolset_package="gcc-toolset-${expected_gcc_major}"

    if ! rpm -qa | grep -q "^${toolset_package}-"; then
        echo ""
        echo "⚠️  WARNING: ${toolset_package} packages are NOT installed!"
        echo "    GCC fallback mechanism cannot work without gcc-toolset packages."
        echo ""
        echo "    Install with:"
        echo "    yum install -y ${toolset_package} ${toolset_package}-gcc ${toolset_package}-gcc-c++"
        echo ""
        return 1
    fi
    return 0
}

verify_gcc_pgo_version() {
    local expected_gcc_major="$1"
    local gcc_actual_version=""
    local gcc_actual_major=""

    if command -v gcc >/dev/null 2>&1; then
        gcc_actual_version=$(gcc --version 2>&1 | head -n1 | awk '{print $3}')
        gcc_actual_major=$(echo "$gcc_actual_version" | cut -d. -f1)
    else
        echo ""
        echo "⚠️  ERROR: GCC compiler not found in PATH!"
        echo "    GCC toolset activation may have failed."
        echo ""
        return 1
    fi

    if [[ "$gcc_actual_major" != "$expected_gcc_major" ]]; then
        echo ""
        echo "⚠️  WARNING: GCC Version Mismatch Detected!"
        echo "    Expected GCC ${expected_gcc_major}.x"
        echo "    Actual:  GCC ${gcc_actual_version}"
        echo ""
        echo "    This usually means gcc-toolset-${expected_gcc_major} failed to activate."
        echo "    Compilation will proceed with system GCC ${gcc_actual_version}."
        echo ""

        # Check if user wants strict mode (abort on mismatch)
        if [[ "$PGO_ABORT_ON_GCC_MISMATCH" = [yY] ]]; then
            echo "❌ PGO_ABORT_ON_GCC_MISMATCH='y' - Aborting compilation."
            exit 1
        fi

        return 1
    else
        echo ""
        echo "✅ GCC Version Verification: PASSED"
        echo "   GCC ${gcc_actual_version} (expected GCC ${expected_gcc_major}.x)"
        echo ""
        return 0
    fi
}

check_pgo_risks() {
    local php_version="${PHPMUVER:-unknown}"
    local gcc_version=""
    local gcc_major=""
    local warnings_found=0

    # Get GCC version
    if command -v gcc >/dev/null 2>&1; then
        gcc_version=$(gcc --version 2>&1 | head -n1 | awk '{print $3}')
        gcc_major=$(echo "$gcc_version" | cut -d. -f1)
    fi

    echo ""
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo "PHP PGO Configuration Risk Assessment"
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo "PHP Version: ${php_version}"
    echo "GCC Version: ${gcc_version}"
    echo ""

    # Check PHP version risks
    if [[ "$php_version" = "8.2" || "$php_version" = "8.1" || "$php_version" = "8.0" || "$php_version" = "7.4" ]]; then
        # Check if this is a patched version (8.3.23+ backport)
        if [[ ! "$PHPVER" =~ 8\.3\.2[3-9]|8\.3\.[3-9][0-9]|8\.4\. ]]; then
            echo "⚠️  WARNING: PHP ${php_version} with PGO"
            echo "    Known issue: xxhash PGO bug (PHP GH-14551)"
            echo "    Affects: PHP ≤8.2 compiled with GCC 13"
            echo "    Risk: Random PHP-FPM crashes, HTTP 500 errors"
            echo "    Recommendation: Upgrade to PHP 8.3.23+ or ensure GCC 12 fallback is active"
            echo ""
            warnings_found=$((warnings_found + 1))
        fi
    fi

    # Check GCC version risks
    case "$gcc_major" in
        14)
            echo "⚠️  WARNING: GCC 14 with PGO"
            echo "    Known issue: SSA corruption bug in GCC 14.2.1 (EL10)"
            echo "    Symptom: 'verify_ssa failed' during prof-use compilation"
            echo "    Recommendation: Use GCC 12 fallback (PHP_PGO_FALLBACK_GCC='y')"
            echo ""
            warnings_found=$((warnings_found + 1))
            ;;
        13)
            if [[ "$php_version" = "8.2" || "$php_version" = "8.1" || "$php_version" = "8.0" || "$php_version" = "7.4" ]]; then
                echo "⚠️  WARNING: GCC 13 + PHP ${php_version} with PGO"
                echo "    Known issue: xxhash PGO bug for PHP ≤8.2"
                echo "    Risk: HIGH - Random crashes and segmentation faults"
                echo "    Recommendation: Enable GCC 12 fallback immediately"
                echo ""
                warnings_found=$((warnings_found + 1))
            fi
            ;;
        12)
            echo "✅ GCC 12 detected: Recommended for PHP PGO (stable)"
            echo ""
            ;;
        11)
            echo "✅ GCC 11 detected: Ultra-conservative option (very stable)"
            echo ""
            ;;
        *)
            echo "ℹ️  GCC ${gcc_version} detected"
            echo ""
            ;;
    esac

    if [[ "$gcc_major" = "${GCC_TOOLSET_VER:-15}" ]]; then
        echo "GCC Toolset ${gcc_major} active; legacy GCC 11/12 fallback is not used."
        return 0
    fi

    # Check if fallback is enabled
    if [[ "$PHP_PGO_FALLBACK_GCC11" = [yY] ]]; then
        echo "✅ PHP_PGO_FALLBACK_GCC11='y' is ENABLED"
        echo "   System will attempt to use GCC 11 for ultra-conservative PGO compilation (PHP ≤8.1)"
        echo ""
    elif [[ "$PHP_PGO_FALLBACK_GCC" = [yY] ]]; then
        echo "✅ PHP_PGO_FALLBACK_GCC='y' is ENABLED"
        echo "   System will attempt to use GCC 12 for safer PGO compilation"
        echo ""
    else
        if [[ $warnings_found -gt 0 ]]; then
            echo "⚠️  PHP_PGO_FALLBACK_GCC='n' and PHP_PGO_FALLBACK_GCC11='n' are DISABLED"
            echo "   Consider enabling fallback to reduce PGO crash risk:"
            echo "   - PHP_PGO_FALLBACK_GCC='y' for GCC 12 (recommended for all PHP versions)"
            echo "   - PHP_PGO_FALLBACK_GCC11='y' for GCC 11 (ultra-conservative, PHP ≤8.1 only)"
            echo "   Set in /etc/centminmod/custom_config.inc"
            echo ""
        fi
    fi

    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"

    if [[ $warnings_found -eq 0 ]]; then
        echo "✅ No high-risk PGO configuration issues detected"
    else
        echo "⚠️  ${warnings_found} potential risk(s) detected - review warnings above"
    fi

    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo ""

    # Give user time to review warnings
    if [[ $warnings_found -gt 0 ]]; then
        echo "Pausing for 5 seconds to review warnings..."
        sleep 5
    fi
}

# Runtime GCC verification for PHP PGO
if [[ "$PHP_PGO" = [yY] && "$DEVTOOLSETFIFTTEEN" != [yY] ]]; then
    if [[ "$DEVTOOLSETELEVEN" = [yY] ]]; then
        echo "PHP PGO: GCC 11 fallback active"
        check_gcc_toolset_packages "11"
        # Verification will happen after scl enable in compile function
    elif [[ "$DEVTOOLSETTWELVE" = [yY] ]]; then
        echo "PHP PGO: GCC 12 fallback active"
        check_gcc_toolset_packages "12"
        # Verification will happen after scl enable in compile function
    elif [[ "$DEVTOOLSETTHIRTEEN" = [yY] ]]; then
        echo "PHP PGO: GCC 13 active (WARNING: xxhash bug risk for PHP ≤8.2)"
        check_gcc_toolset_packages "13"
    elif [[ "$DEVTOOLSETFOURTEEN" = [yY] ]]; then
        echo "PHP PGO: GCC 14 active (WARNING: SSA corruption bug risk in 14.2.1)"
        check_gcc_toolset_packages "14"
    fi
fi

#############################################################################

if [[ "$FORCE_IPVFOUR" != [yY] ]]; then
  ipv_forceopt=""
  ipv_forceopt_wget=""
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
else
  ipv_forceopt='4'
  ipv_forceopt_wget=' -4'
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
fi

#############################################################
TOTALMEM=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
TOTALSWAPMEM=$(awk '/SwapTotal: / {print $2}' /proc/meminfo | head -n1)
ISLOWMEMPHP='780000'
#############################################################
# Formulas
TOTALMEMMB=`echo "scale=0;$TOTALMEM/1024" | bc`
ISLOWMEMPHPMB=`echo "scale=0;$ISLOWMEMPHP/1024" | bc`
CHECKLOWMEMPHP=`expr $TOTALMEM \< $ISLOWMEMPHP`
#############################################################
PLIBDIR='/usr'
PHPMVER=$(echo "$PHP_VERSION" | cut -d . -f1,2)

# Check and rebuild OpenSSL if needed before PHP configuration
check_openssl_shared_libraries

# Check and rebuild libzip if it's using wrong OpenSSL version
check_libzip_openssl_dependency

echo "PHP configure stage"
echo

# compiling PHP with LTO support takes 2-4x times the memory
# and cpu resources to do and takes 2-4x times longer to compile
# so only do it for servers with enough cpu cores and memory
if [[ "$PHP_LTO_FORCE" != [yY] && "$CPUS_LTO" -lt '16' && "$TOTALMEMMB" -lt '31000' ]]; then
  PHP_LTO='n'
elif [[ "$PHP_LTO_FORCE" != [yY] && "$CPUS_LTO" -lt '16' && "$TOTALMEMMB" -gt '31000' ]]; then
  PHP_LTO='n'
fi

install_libgd_external() {
  # using --with-external-gd flag only supported in PHP 7.4+ and PHP 8.0+
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHP_LIBGD_EXTERNAL" = [yY] ]] && [[ "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
    echo
    echo "Internal libgd ${LIBGD_EXTERNAL_VER} external PHP version"
    echo
    pushd "$DIR_TMP"
    rm -rf "${DIR_TMP}/libgd-${LIBGD_EXTERNAL_VER}"
    rm -rf "${DIR_TMP}/libgd-${LIBGD_EXTERNAL_VER}.tar.gz"
    if [ ! -f "libgd-${LIBGD_EXTERNAL_VER}.tar.gz" ]; then
    wget${ipv_forceopt_wget} "https://github.com/libgd/libgd/releases/download/gd-${LIBGD_EXTERNAL_VER}/libgd-${LIBGD_EXTERNAL_VER}.tar.gz"
    tar xvzf "libgd-${LIBGD_EXTERNAL_VER}.tar.gz"
    fi
    cd "libgd-${LIBGD_EXTERNAL_VER}"
    if [[ "$LIBGD_EXTERNAL_VER" = '2.3.3' ]]; then
      echo "Downloading and applying libgd patch for version 2.3.3..."
      
      # Define the patch name
      libgd_patch_name="gdflip.patch"
      
      # Download the patch
      wget${ipv_forceopt_wget} https://github.com/libgd/libgd/commit/f4bc1f5c26925548662946ed7cfa473c190a104a.patch -O $libgd_patch_name
      
      # Attempt to apply the patch
      if patch -p1 < $libgd_patch_name; then
        echo "Patch applied successfully for libgd version 2.3.3"
      else
        echo "Patching failed for libgd version 2.3.3"
        
        # Check each target file for .orig and .rej files
        # Create a temporary file
        temp_file=$(mktemp)
        
        # Use grep to find the necessary information and store it in the temporary file
        grep -oP '(?<=\+\+\+ )[^\s]+' "$libgd_patch_name" > "$temp_file"
        
        # Read from the temporary file
        while read -r file; do
          # Remove the 'b/' prefix from the filename
          file=$(echo "$file" | sed 's/b\///')
          # Check if the original and reject files exist
          if [[ -f "$file.orig" && -f "$file.rej" ]]; then
            echo "Restoring original file: $file"
            mv -f "$file.orig" "$file"
            rm "$file.rej"
          fi
        done < "$temp_file"
        
        # Remove the temporary file
        rm "$temp_file"
      fi

      # CVE-2026-9672 GIF decoder fix, not in any libgd release yet
      if patch -p1 < "$CUR_DIR/patches/libgd/libgd-2.3.3-cve-2026-9672.patch"; then
        echo "Patch applied successfully for libgd 2.3.3 CVE-2026-9672"
      else
        echo "Error: libgd 2.3.3 CVE-2026-9672 patch failed to apply"
        popd
        return 1
      fi
    fi

    make clean
    GD_AVIF_OPT=""
    if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHP_GD_AVIF" = [yY] ]]; then
      # every PHP version shares this libgd, so build it with AVIF for PHP 7.4/8.0 too;
      # without libavif-devel, --with-avif would stop the libgd build
      if [[ -z "$(rpm -qa libavif-devel)" ]]; then
        $YUMDNFBIN -y install libavif-devel
      fi
      if [[ -n "$(rpm -qa libavif-devel)" ]]; then
        GD_AVIF_OPT=' --with-avif'
      else
        cecho "libavif-devel install failed: building libgd without AVIF support" $boldyellow
      fi
    fi
    ./configure --prefix="/usr/local/libgd/${LIBGD_EXTERNAL_VER}"${GD_AVIF_OPT}
    make -j$(nproc)
    make install
    check_libgd_external=$?
    if [[ "$check_libgd_external" -eq '0' ]]; then
      echo "export GDLIB_CFLAGS='-I/usr/local/libgd/${LIBGD_EXTERNAL_VER}/include'"
      export GDLIB_CFLAGS="-I/usr/local/libgd/${LIBGD_EXTERNAL_VER}/include"
      echo "export GDLIB_LIBS='-L/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib -lgd'"
      export GDLIB_LIBS="-L/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib -lgd"
      #LIBGD_RPATH=" -Wl,-rpath,/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib"
      #LIBGD_PKG_CONFIG_PATH="/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib/pkgconfig:"
      # if [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' ]]; then
      #   echo "export LD_LIBRARY_PATH=/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib:$LD_LIBRARY_PATH"
      #   export LD_LIBRARY_PATH=/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib:$LD_LIBRARY_PATH
      #   echo "export PKG_CONFIG_PATH=/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib/pkgconfig:/usr/local/lib/pkgconfig:/usr/lib64/pkgconfig:/usr/share/pkgconfig:$PKG_CONFIG_PATH"
      #   export PKG_CONFIG_PATH=/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib/pkgconfig:/usr/local/lib/pkgconfig:/usr/lib64/pkgconfig:/usr/share/pkgconfig:$PKG_CONFIG_PATH
      # fi
    fi
    # ls -lAhR "/usr/local/libgd/${LIBGD_EXTERNAL_VER}"
    # PKG_CONFIG_PATH="/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib/pkgconfig" pkg-config --modversion gdlib
    # PKG_CONFIG_PATH="/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib/pkgconfig" pkg-config  gdlib --cflags
    # PKG_CONFIG_PATH="/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib/pkgconfig" pkg-config  gdlib --libs
    popd
  fi
}

if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPSWOOLE" = [yY] ]] && [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  SWOOLE_OPT=' --with-swoole'
else
  SWOOLE_OPT=""
fi

# key on PHPVER_ID, the PHP being built; PHPMVER is the default PHP_VERSION, not a menu 5 target
if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHP_GD_AVIF" = [yY] ]] && [[ "$PHPVER_ID" -ge '80100' ]]; then
  if [[ -z "$(rpm -qa libavif-devel)" ]]; then 
    $YUMDNFBIN -y install libavif-devel
  fi
  PHP_LIBAVIF_OPT=' --with-avif'
else
  PHP_LIBAVIF_OPT=""
fi

# Enable Foreign Function Interface FFI extension
# for PHP 7.4+ https://wiki.php.net/rfc/ffi
# key on PHPVER_ID, the PHP being built; PHPMVER is the default PHP_VERSION, not a menu 5 target
if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPVER_ID" -ge '70400' ]]; then
  if [[ -z "$(rpm -qa libffi-devel)" ]]; then
    yum -q -y install libffi-devel
  fi
  FFI_OPT=' --with-ffi'
  # EL9 libffi.pc reports -L/usr/lib64/../lib64, which PHP's configure does
  # not treat as a system path, so it lands ahead of the external libgd path.
  # The gdImageCreateFromAvif check then runs against the gd-devel libgd
  # (built without AVIF) and PHP silently disables GD AVIF support.
  if [[ "$(pkg-config --libs libffi 2>/dev/null)" = *'/../'* ]]; then
    export FFI_LIBS='-lffi'
  fi
else
  FFI_OPT=""
fi

# enable CentOS 7 systemd integration for PHP-FPM versions 5.5 and higher
# http://www.php.net/ChangeLog-5.php#5.5.0
if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
  if [[ "$PHPMVER" = 5.5 || "$PHPMUVER" = 5.5 || "$PHPMVER" = 5.6 || "$PHPMUVER" = 5.6 || "$PHPMVER" = 7.0 || "$PHPMUVER" = 7.0 || "$PHPMVER" = 7.1 || "$PHPMUVER" = 7.1 || "$PHPMVER" = 7.2 || "$PHPMUVER" = 7.2 || "$PHPMVER" = 7.3 || "$PHPMUVER" = 7.3 || "$PHPMVER" = 7.4 || "$PHPMUVER" = 7.4 || "$PHPMVER" = 7.5 || "$PHPMUVER" = 7.5 || "$PHPMVER" = 8.0 || "$PHPMUVER" = 8.0 || "$PHPMVER" = 8.1 || "$PHPMUVER" = 8.1 || "$PHPMVER" = 8.2 || "$PHPMUVER" = 8.2 || "$PHPMVER" = 8.3 || "$PHPMUVER" = 8.3 || "$PHPVER_ID" -ge '80000' ]]; then
    if [[ $(rpm -q systemd-devel >/dev/null 2>&1; echo $?) != '0' ]]; then
      $YUMDNFBIN -y install systemd-devel --disableplugin=priorities >/dev/null 2>&1
    fi
    # without systemd-devel, configure aborts with "Your system does not support systemd"
    # (i.e. the install above failed on unreachable repos); php-fpm.service is Type=forking
    # so php-fpm runs fine without the systemd integration
    if [[ $(rpm -q systemd-devel >/dev/null 2>&1; echo $?) = '0' ]]; then
      FPMSYSTEMD_INTEGRATEOPT=' --with-fpm-systemd'
    else
      cecho "systemd-devel install failed: building PHP-FPM without --with-fpm-systemd" $boldyellow
      FPMSYSTEMD_INTEGRATEOPT=""
    fi
  else
    FPMSYSTEMD_INTEGRATEOPT=""
  fi
else
  FPMSYSTEMD_INTEGRATEOPT=""
fi

# Disabled by default as currently PHP seems to fail to 
# compile some of the PHP extensions with GCC 8
# if [[ "$DEVTOOLSETEIGHT" = [yY] ]]; then
#   DEVTOOLSETEIGHT='n'
# fi

# If PHP 5.3 detected disable PHP EMBED SAPI
# https://community.centminmod.com/posts/63877/
if [[ "$PHPMVER" = 5.3 || "$PHPMUVER" = 5.3 ]]; then
  PHPEMBED='n'
  GCCINTEL_PHP='n'
fi

# separate make threads for PHP compiles
if [ -f /proc/user_beancounters ]; then
    # CPUS='1'
    # MAKETHREADS_PHP=" -j$CPUS"
    # speed up make
    CPUS_MAKEPHP=$(grep -c "processor" /proc/cpuinfo)
    if [[ "$(grep -o 'AMD EPYC 7601' /proc/cpuinfo | sort -u)" = 'AMD EPYC 7601' ]]; then
        # 7601 at 12 cpu cores has 3.20hz clock frequency https://en.wikichip.org/wiki/amd/epyc/7601
        # while greater than 12 cpu cores downclocks to 2.70Ghz
        CPUS_MAKEPHP=12
    elif [[ "$(grep -o 'AMD EPYC 7551' /proc/cpuinfo | sort -u)" = 'AMD EPYC 7551' ]]; then
        # 7551P at 12 cpu cores has 3.0Ghz clock frequency https://en.wikichip.org/wiki/amd/epyc/7551p
        # while greater than 12 cpu cores downclocks to 2.55Ghz
        CPUS_MAKEPHP=12
    elif [[ "$(grep -o 'AMD EPYC 7401' /proc/cpuinfo | sort -u)" = 'AMD EPYC 7401' ]]; then
        # 7401P at 12 cpu cores has 3.0Ghz clock frequency https://en.wikichip.org/wiki/amd/epyc/7401p
        # while greater than 12 cpu cores downclocks to 2.8Ghz
        CPUS_MAKEPHP=12
    elif [[ "$(grep -o 'AMD EPYC 7371' /proc/cpuinfo | sort -u)" = 'AMD EPYC 7371' ]]; then
        # 7371 at 8 cpu cores has 3.8Ghz clock frequency https://en.wikichip.org/wiki/amd/epyc/7371
        # while greater than 8 cpu cores downclocks to 3.6Ghz
        CPUS_MAKEPHP=8
    fi
    if [[ "$CPUS_MAKEPHP" -gt '8' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/4" | bc)
          if [[ "$(echo "$CPUS_MAKEPHP/2" | bc)" -lt '2' ]]; then
            CPUS_MAKEPHPLTO='2'
          elif [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP+2" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '8' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/4" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP+1" | bc)
        fi
    else
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/4" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    fi
    MAKETHREADS_PHP=" -j$CPUS_MAKEPHP"
else
    # speed up make
    CPUS_MAKEPHP=$(grep -c "processor" /proc/cpuinfo)
    if [[ "$CPUS_MAKEPHP" -eq '64' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/32" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '56' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/28" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '48' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/24" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '40' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/20" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '32' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/16" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '24' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/12" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '16' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/8" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '12' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/6" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi    
    elif [[ "$CPUS_MAKEPHP" -eq '10' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/5" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -eq '8' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/4" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP+1" | bc)
        fi
    elif [[ "$CPUS_MAKEPHP" -gt '8' ]]; then
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/4" | bc)
          if [[ "$(echo "$CPUS_MAKEPHP/2" | bc)" -lt '2' ]]; then
            CPUS_MAKEPHPLTO='2'
          elif [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP+2" | bc)
        fi
    else
        if [[ "$PHP_LTO" = [yY] ]]; then
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
          CPUS_MAKEPHPLTO=$(echo "$CPUS_MAKEPHP/4" | bc)
          if [[ "$CPUS_MAKEPHPLTO" -lt '1' ]]; then
            CPUS_MAKEPHPLTO='1'
          fi
        else
          CPUS_MAKEPHP=$(echo "$CPUS_MAKEPHP" | bc)
        fi
    fi
    MAKETHREADS_PHP=" -j$CPUS_MAKEPHP"
fi

oniguruma_check

DETECTOPENSSL_ONEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2)
DETECTOPENSSL_ONEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-3 | grep -o 1.1.1)
DETECTOPENSSL_THREEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.0)
DETECTOPENSSL_THREEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.1)
DETECTOPENSSL_THREETWO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.2)
DETECTOPENSSL_THREETHREE=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.3)
DETECTOPENSSL_THREEFOUR=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.4)
# el9 uses OpenSSL 3.0 and is not supported for PHP builds <=8.0
# el10 uses OpenSSL 3.2 and is not supported for PHP builds <=8.0
# for PHP 7.4 to 8.0, use OpenSSL 1.1.1 instead
# https://bugs.php.net/bug.php?id=81540
# key on PHPVER_ID, the PHP being built; PHPMVER is the default PHP_VERSION, not a menu 5 target
if [[ "$CENTOS_NINE" -eq '9' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '80100' ]]; then
  PHP_CUSTOMSSL='n'
  PHP_PATCH_OPENSSL_THREE='n'
fi
if [[ "$CENTOS_TEN" -eq '10' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '80100' ]]; then
  PHP_CUSTOMSSL='n'
  PHP_PATCH_OPENSSL_THREE='n'
fi
if [[ "$CENTOS_NINE" -eq '9' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '70400' && "$PHPVER_ID" -lt '80100' ]]; then
  PHP_CUSTOMSSL='y'
fi
if [[ "$CENTOS_TEN" -eq '10' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '70400' && "$PHPVER_ID" -lt '80100' ]]; then
  PHP_CUSTOMSSL='y'
fi
if [[ "$CENTOS_NINE" -eq '9' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' ]]; then
  PHP_CUSTOMSSL='y'
fi
if [[ "$CENTOS_TEN" -eq '10' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' ]]; then
  PHP_CUSTOMSSL='y'
fi

# disable PHP custom openssl for el8 unless force flag enabled
# EL8 already uses system OpenSSL 1.1.1 which has best performance
if [[ "$CENTOS_EIGHT" -eq '8' && "$PHP_CUSTOMSSL_FORCE" != [yY] ]]; then
  PHP_CUSTOMSSL='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
  PHP_CUSTOMSSL='y'
fi
# disable PHP custom openssl for el7 unless force flag enabled
# due to additional package updates required to work 100%
if [[ "$CENTOS_SEVEN" -eq '7' && "$PHP_CUSTOMSSL_FORCE" != [yY] ]]; then
  PHP_CUSTOMSSL='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
  PHP_CUSTOMSSL='y'
fi
# if OpenSSL 3.0/3.1/3.2 are detected and PHP <=7.3.x used, disable custom
# PHP OpenSSL compiles as PHP 5.x to 7.3 do not support OpenSSL 3.x
# PHP 7.4 and 8.0 have backported OpenSSL 3.x supporting patches enabled
if [[ "$DETECTOPENSSL_THREEZERO" = '3.0' || "$DETECTOPENSSL_THREEONE" = '3.1' || "$DETECTOPENSSL_THREETWO" = '3.2' || "$DETECTOPENSSL_THREETHREE" = '3.3' || "$DETECTOPENSSL_THREEFOUR" = '3.4' ]] && [[ "$PHPMVER" = '5.6' || "$PHPMUVER" = '5.6' || "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' ]] && [[ "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
  PHP_CUSTOMSSL='n'
fi

if ! php_customssl_openssl_ensure; then
  echo "ERROR: OpenSSL ${OPENSSL_VERSION} for PHP_CUSTOMSSL could not be built in ${OPENSSL_CUSTOMPATH}" >&2
  return 1
fi

if ! php_el7_zlib_ensure; then
  echo "ERROR: zlib ${NGINX_ZLIBVER} for PHP ${PHPVER_ID} could not be built in /opt/zlib_php" >&2
  return 1
fi

if [[ "$PHP_CUSTOMSSL" != [yY] && "$PHP_LDMOLD" = [yY] && -f /usr/bin/mold ]]; then
  # PHP mold linker not compatible with custom OpenSSL 1.1.1 PHP builds
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then 
    PHP_MOLDOPT=' -fuse-ld=mold'
  else
    PHP_MOLDOPT=' -B/usr/bin/mold'
  fi
elif [[ "$PHP_CUSTOMSSL" != [yY] && "$PHP_LDMOLD" = [yY] && -s /usr/local/libexec/mold ]]; then
  # PHP mold linker not compatible with custom OpenSSL 1.1.1 PHP builds
  PHP_MOLDOPT=' -B/usr/local/libexec/mold'
else
  PHP_MOLDOPT=""
fi

# whether to switch from system used zlib to cloudflare zlib performance
# fork for php conmpilations for cpus supporting SSE4.2 at least
CHECK_PCLMUL=$(gcc -c -Q -march=native --help=target | grep -E '[enabled]|mtune|march' | grep 'mpclmul' | grep -o enabled)
CLOUDFLARE_ZLIBPHP='n'
if [[ "$CLOUDFLARE_ZLIBPHP" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' ]]; then
  # check if static libz.a installed usually as result of compiling nginx with
  # CLOUDFLARE_ZLIB='y' set but if not installed run install function from inc/zlib.inc
   if [[ "$(uname -m)" = 'x86_64' ]]; then
      ZLIBLIBDIR='lib64'
  else
      ZLIBLIBDIR='lib'
   fi
  if [ ! -f "/usr/local/zlib-cf/${ZLIBLIBDIR}/libz.a" ]; then
    install_cfzlibstartdir=$(pwd)
    install_cfzlib
    cd $install_cfzlibstartdir
    ZLIBPHP_OPT='--with-zlib-dir=/usr/local/zlib-cf'
    # export CFLAGS="-I/usr/local/zlib-cf/include";
    # export LDFLAGS="-L/usr/local/zlib-cf/lib" 
    # export LD_LIBRARY_PATH="/usr/local/zlib-cf/lib";
    # export PHP_RPATH="/usr/local/zlib-cf/lib"; 
  elif [ -f "/usr/local/zlib-cf/${ZLIBLIBDIR}/libz.a" ]; then
    ZLIBPHP_OPT='--with-zlib-dir=/usr/local/zlib-cf'
    if [[ "$(uname -m)" = 'x86_64' ]]; then
        ln -sf /usr/local/zlib-cf/lib /usr/local/zlib-cf/lib64
    fi
  fi
else
  ZLIBPHP_OPT='--with-zlib'
fi

# php modules to disable for low memory installs if
# LOWMEM_INSTALL='y' is set 
# https://community.centminmod.com/posts/46321/
if [[ "$LOWMEM_INSTALL" = [yY] ]]; then
  SQLLITEOPT=' --without-sqlite3'
  PDOSQLLITE_OPT=' --without-pdo-sqlite'
else
  PDOSQLLITE_OPT=' --with-pdo-sqlite'
  if [[ -z "$(rpm -qa sqlite-devel)" ]]; then
    yum -q -y install sqlite-devel
  fi
fi

# php 7.2 & 7.3 specific config options
# Argon2 passwords https://wiki.php.net/rfc/argon2_password_hash
# libsodium https://wiki.php.net/rfc/libsodium
# https://github.com/jedisct1/libsodium
# disable temporarily for php 7.2.0 due to libzip compile errors
# https://gist.github.com/centminmod/d1b48ef88bda29a7e352b90fd7111ac1

if [[ "$CENTOS_SIX" = '6' ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  DEVTOOLSET_PHP='y'
  GCCINTEL_PHP='y'
  # kerberos / krb5 and krb5-gasspi YUM packages on CentOS 6 is missing .pc files
  # required for pkg-config to find location of dependency libraries for PHP 7.4+
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    LIBDIR_KERBEROS='lib64'
    LIBDIR_JPEG='lib64'
    LIBDIR_SASL='lib64'
    LIBDIR_GD='lib64'
  else
    LIBDIR_KERBEROS='lib'
    LIBDIR_JPEG='lib'
    LIBDIR_SASL='lib'
    LIBDIR_GD='lib'
  fi
  export KERBEROS_CFLAGS='-I/usr/include'
  export KERBEROS_LIBS="-L/usr/${LIBDIR_KERBEROS} -lkrb5 -lk5crypto -lgssapi_krb5"
  export JPEG_CFLAGS='-I/usr/include'
  export JPEG_LIBS="-L/usr/${LIBDIR_JPEG} -ljpeg"
  export SASL_CFLAGS='-I/usr/include'
  export SASL_LIBS="-L/usr/${LIBDIR_SASL}"
  export GD_CFLAGS='-I/usr/include'
  export GD_LIBS="-L/usr/${LIBDIR_GD} -lgd"
  # PHP 7.4 sqlite requires >3.7 but centos 6 only has sqlite 3.6.20
  if [[ "$(uname -m)" = 'x86_64' && ! -f "$DIR_TMP/sqlite-3.7.9-1.el6.art.x86_64.rpm" ]]; then
    wget${ipv_forceopt_wget} http://www6.atomicorp.com/channels/atomic/centos/6/x86_64/RPMS/sqlite-3.7.9-1.el6.art.x86_64.rpm -O "$DIR_TMP/sqlite-3.7.9-1.el6.art.x86_64.rpm"
    # yum -y localinstall $DIR_TMP/sqlite-3.7.9-1.el6.art.x86_64.rpm
  elif [[ "$(uname -m)" != 'x86_64' && ! -f "$DIR_TMP/sqlite-3.7.9-1.el6.art.i686.rpm" ]]; then
    wget${ipv_forceopt_wget} http://www6.atomicorp.com/channels/atomic/centos/6/x86_64/RPMS/sqlite-3.7.9-1.el6.art.i686.rpm -O "$DIR_TMP/sqlite-3.7.9-1.el6.art.i686.rpm"
    # yum -y localinstall $DIR_TMP/sqlite-3.7.9-1.el6.art.i686.rpm
  fi
  if [[ "$(uname -m)" = 'x86_64' && ! -f "$DIR_TMP/sqlite-devel-3.7.9-1.el6.art.x86_64.rpm" ]]; then
    wget${ipv_forceopt_wget} http://www6.atomicorp.com/channels/atomic/centos/6/x86_64/RPMS/sqlite-devel-3.7.9-1.el6.art.x86_64.rpm -O "$DIR_TMP/sqlite-devel-3.7.9-1.el6.art.x86_64.rpm"
    # yum -y localinstall $DIR_TMP/sqlite-devel-3.7.9-1.el6.art.x86_64.rpm
  elif [[ "$(uname -m)" != 'x86_64' && ! -f "$DIR_TMP/sqlite-devel-3.7.9-1.el6.art.i686.rpm" ]]; then
    wget${ipv_forceopt_wget} http://www6.atomicorp.com/channels/atomic/centos/6/x86_64/RPMS/sqlite-devel-3.7.9-1.el6.art.i686.rpm -O "$DIR_TMP/sqlite-devel-3.7.9-1.el6.art.i686.rpm"
    # yum -y localinstall $DIR_TMP/sqlite-devel-3.7.9-1.el6.art.i686.rpm
  fi
  if [[ "$(uname -m)" = 'x86_64' && -f "$DIR_TMP/sqlite-3.7.9-1.el6.art.x86_64.rpm" && -f "$DIR_TMP/sqlite-devel-3.7.9-1.el6.art.x86_64.rpm" ]]; then
    yum -y localinstall $DIR_TMP/sqlite-3.7.9-1.el6.art.x86_64.rpm $DIR_TMP/sqlite-devel-3.7.9-1.el6.art.x86_64.rpm
  fi
  if [[ "$(uname -m)" != 'x86_64' && -f "$DIR_TMP/sqlite-3.7.9-1.el6.art.i686.rpm" && -f "$DIR_TMP/sqlite-devel-3.7.9-1.el6.art.i686.rpm" ]]; then
    yum -y localinstall $DIR_TMP/sqlite-3.7.9-1.el6.art.i686.rpm $DIR_TMP/sqlite-devel-3.7.9-1.el6.art.i686.rpm
  fi
fi

if [[ "$PHPDEBUGMODE" = [yY] ]]; then
  PHPDEBUGOPT=' --enable-debug'
else
  PHPDEBUGOPT=''
fi

# ZOPCACHE_OVERRIDE=y allows you to override PHP 5.5-7.x's inbuilt included Zend Opcache version with one available from pecl site
if [[ -n "$PHPMUVER" && "$PHPMUVER" = 5.[234] || "$PHPMVER" = 5.[234] ]]; then
    OPCACHEOPT=''
# PHP 8.5+ has opcache built-in without --enable-opcache/--disable-opcache flags
elif [[ "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPMVER" = '8.6' || "$PHPMUVER" = '8.6' ]]; then
    OPCACHEOPT=''
elif [[ "$ZOPCACHE_OVERRIDE" = [yY] || "$ZOPCACHEDFT" = [nN] || "$zendopcacheon" = [nN] ]]; then
    OPCACHEOPT=' --disable-opcache'
else
    OPCACHEOPT=' --enable-opcache'
fi

if [[ ! -f /usr/include/readline/readline.h || ! -f /usr/include/editline/readline.h ]]; then
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    time yum${CACHESKIP} -q -y install readline-devel libedit-devel --disablerepo=rpmforge,epel
    sar_call
  else
    time yum${CACHESKIP} -q -y install readline-devel libedit-devel --disablerepo=epel
    sar_call
  fi
fi

# xxhash-devel
if [ ! -f /usr/include/xxhash.h ]; then
  time yum${CACHESKIP} -y install xxhash xxhash-devel
  sar_call
fi

# Microsoft SQL Server PHP driver support
if [[ ! -f /usr/include/sql.h && "$PHPMSSQL" = [yY] ]] && [[ ! -f /usr/include/sqldb.h && "$PHPMSSQL" = [yY] ]]; then
  yum -q -y install unixODBC-devel freetds-devel
  sar_call
elif [[ ! -f /usr/include/sql.h && "$PHPMSSQL" = [yY] ]] && [[ -f /usr/include/sqldb.h && "$PHPMSSQL" = [yY] ]]; then
  yum -q -y install unixODBC-devel
  sar_call
elif [[ ! -f /usr/include/sqldb.h && "$PHPMSSQL" = [yY] ]] && [[ -f /usr/include/sql.h && "$PHPMSSQL" = [yY] ]]; then
  yum -q -y install freetds-devel
  sar_call
fi

if [[ ! -f /usr/bin/xslt-config ]]; then
  yum -q -y install libxslt libxslt-devel
  sar_call
fi

# for PHP versions lower than 7.1 switch back to system libicu versions for compatibility
if [[ "$PHPMVER" = 5.[23456] ]]; then
  NEWLIBICU='n'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMVER" = '7.0' ]]; then
  NEWLIBICU='n'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMVER" = '7.1' ]]; then
  NEWLIBICU='n'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMVER" = '7.2' ]]; then
  NEWLIBICU='n'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMVER" = '7.3' ]]; then
  NEWLIBICU='y'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMVER" = '7.4' ]]; then
  NEWLIBICU='y'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  NEWLIBICU='y'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMUVER" = 5.[23456] ]]; then
  NEWLIBICU='n'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMUVER" = '7.0' ]]; then
  NEWLIBICU='n'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMUVER" = '7.1' ]]; then
  NEWLIBICU='n'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMUVER" = '7.2' ]]; then
  NEWLIBICU='n'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMUVER" = '7.3' ]]; then
  NEWLIBICU='y'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMUVER" = '7.4' ]]; then
  NEWLIBICU='y'
  echo "NEWLIBICU=$NEWLIBICU"
fi
if [[ "$PHPMUVER" = '7.4' || "$PHPMUVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  NEWLIBICU='y'
  echo "NEWLIBICU=$NEWLIBICU"
  # check if libicu73 is available
  if [[ "$(yum -q list libicu73 libicu73-devel --enablerepo=remi --disablerepo=epel | grep -ow 'libicu73-devel')" = 'libicu73-devel' ]]; then
    if [[ "$NEWLIBICU" = [yY] && ! "$(ls /usr/lib64/icu/73* 1> /dev/null 2>&1)" && "$CENTOS_NINE" = '9' && -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel"
      yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel
      # if [ "$(rpm -qa libicu)" ]; then
      #   yum -y remove libicu
      # fi
      sar_call
    elif [[ "$NEWLIBICU" = [yY] && ! "$(ls /usr/lib64/icu/73* 1> /dev/null 2>&1)" && "$CENTOS_NINE" = '9' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel
      # if [ "$(rpm -qa libicu)" ]; then
      #   yum -y remove libicu
      # fi
      sar_call
    elif [[ "$NEWLIBICU" = [yY] && ! "$(ls /usr/lib64/icu/73* 1> /dev/null 2>&1)" && "$CENTOS_EIGHT" = '8' && -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel"
      yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel
      # if [ "$(rpm -qa libicu)" ]; then
      #   yum -y remove libicu
      # fi
      sar_call
    elif [[ "$NEWLIBICU" = [yY] && ! "$(ls /usr/lib64/icu/73* 1> /dev/null 2>&1)" && "$CENTOS_EIGHT" = '8' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel
      # if [ "$(rpm -qa libicu)" ]; then
      #   yum -y remove libicu
      # fi
      sar_call
    fi
  else
    if [[ "$NEWLIBICU" = [yY] && ! "$(ls /usr/lib64/icu/69* 1> /dev/null 2>&1)" && "$CENTOS_NINE" = '9' && -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel"
      yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel
      # if [ "$(rpm -qa libicu)" ]; then
      #   yum -y remove libicu
      # fi
      sar_call
    elif [[ "$NEWLIBICU" = [yY] && ! "$(ls /usr/lib64/icu/69* 1> /dev/null 2>&1)" && "$CENTOS_NINE" = '9' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=epel
      # if [ "$(rpm -qa libicu)" ]; then
      #   yum -y remove libicu
      # fi
      sar_call
    elif [[ "$NEWLIBICU" = [yY] && ! "$(ls /usr/lib64/icu/69* 1> /dev/null 2>&1)" && "$CENTOS_EIGHT" = '8' && -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel"
      yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel
      # if [ "$(rpm -qa libicu)" ]; then
      #   yum -y remove libicu
      # fi
      sar_call
    elif [[ "$NEWLIBICU" = [yY] && ! "$(ls /usr/lib64/icu/69* 1> /dev/null 2>&1)" && "$CENTOS_EIGHT" = '8' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=epel
      # if [ "$(rpm -qa libicu)" ]; then
      #   yum -y remove libicu
      # fi
      sar_call
    fi
  fi
fi

if [[ ! -f /usr/bin/icu-config ]]; then
  if [[ "$NEWLIBICU" = [yY] && "$CENTOS_NINE" = '9' && -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/rpmforge.repo ]]; then
    if [[ "$(yum -q list libicu73 libicu73-devel --enablerepo=remi --disablerepo=epel | grep -ow 'libicu73-devel')" = 'libicu73-devel' ]]; then
      echo "yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel"
      yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel
    else
      echo "yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel"
      yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel
    fi
    sar_call
  elif [[ "$NEWLIBICU" = [yY] && "$CENTOS_NINE" = '9' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
    if [[ "$(yum -q list libicu73 libicu73-devel --enablerepo=remi --disablerepo=epel | grep -ow 'libicu73-devel')" = 'libicu73-devel' ]]; then
      echo "yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel
    else
      echo "yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=epel
    fi
    sar_call
  elif [[ "$NEWLIBICU" = [yY] && "$CENTOS_EIGHT" = '8' && -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/rpmforge.repo ]]; then
    if [[ "$(yum -q list libicu73 libicu73-devel --enablerepo=remi --disablerepo=epel | grep -ow 'libicu73-devel')" = 'libicu73-devel' ]]; then
      echo "yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel"
      yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel
    else
      echo "yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel"
      yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=rpmforge,epel
    fi
    sar_call
  elif [[ "$NEWLIBICU" = [yY] && "$CENTOS_EIGHT" = '8' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
    if [[ "$(yum -q list libicu73 libicu73-devel --enablerepo=remi --disablerepo=epel | grep -ow 'libicu73-devel')" = 'libicu73-devel' ]]; then
      echo "yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu73 libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel
    else
      echo "yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu69 libicu69-devel --allowerasing --enablerepo=remi --disablerepo=epel
    fi
    sar_call
  elif [[ "$NEWLIBICU" = [yY] && "$CENTOS_SEVEN" = '7' && -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/rpmforge.repo ]]; then
    echo "yum -y install libicu62 libicu62-devel --enablerepo=remi --disablerepo=rpmforge,epel"
    yum -y install libicu62 libicu62-devel --enablerepo=remi --disablerepo=rpmforge,epel
    sar_call
  elif [[ "$NEWLIBICU" = [yY] && "$CENTOS_SEVEN" = '7' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
    echo "yum -y install libicu62 libicu62-devel --enablerepo=remi --disablerepo=epel"
    yum -y install libicu62 libicu62-devel --enablerepo=remi --disablerepo=epel
    sar_call
  elif [[ "$CENTOS_SIX" = '6' && -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/rpmforge.repo ]]; then
    echo "yum -y install libicu-last libicu-last-devel --enablerepo=remi --disablerepo=rpmforge,epel"
    yum -y install libicu-last libicu-last-devel --enablerepo=remi --disablerepo=rpmforge,epel
    sar_call
  elif [[ "$CENTOS_SIX" = '6' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
    echo "yum -y install libicu-last libicu-last-devel --enablerepo=remi --disablerepo=epel"
    yum -y install libicu-last libicu-last-devel --enablerepo=remi --disablerepo=epel
    sar_call
  elif [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    echo "yum -y install libicu libicu-devel --disablerepo=rpmforge,epel"
    yum -y install libicu libicu-devel --disablerepo=rpmforge,epel
    sar_call
  else
    echo "yum -y install libicu libicu-devel --disablerepo=epel"
    yum -y install libicu libicu-devel --disablerepo=epel
    sar_call
  fi
fi
# echo "NEWLIBICU=$NEWLIBICU PHPMVER=$PHPMVER PHPMUVER=$PHPMUVER sleep 60"
# sleep 60
if [[ "$NEWLIBICU" = [yY] && "$CENTOS_SEVEN" = '7' && -f /etc/yum.repos.d/remi.repo && -f /usr/bin/icu-config && "$(/usr/bin/icu-config --version| cut -d . -f1)" -lt '62' ]]; then
  # update centos 7 libicu 50.1 version to remi yum repo provided libicu 62.1 version
  echo "yum -y install libicu62 --enablerepo=remi"
  yum -y install libicu62 --enablerepo=remi
  echo "yum -y swap libicu-devel libicu62-devel --enablerepo=remi"
  yum -y swap libicu-devel libicu62-devel --enablerepo=remi
fi
# for PHP versions lower than 7.1 switch back to system libicu versions for compatibility
if [[ "$NEWLIBICU" = [nN] && "$CENTOS_SEVEN" = '7' && -f /etc/yum.repos.d/remi.repo && -f /usr/bin/icu-config ]] && [[ "$(/usr/bin/icu-config --version| cut -d . -f1)" -gt '50' ]]; then
  echo "downgrade libicu back from $(/usr/bin/icu-config --version| cut -d . -f1) to earlier version"
  # update centos 7 libicu 50.1 version to remi yum repo provided libicu 62.1 version
  if [ "$(rpm -ql libicu62)" ]; then
    echo "yum -y remove libicu62 --enablerepo=remi"
    yum -y remove libicu62 --enablerepo=remi
    if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
      echo "yum -q -y install libicu-devel --disablerepo=rpmforge,epel"
      yum -y install libicu-devel --disablerepo=rpmforge,epel
    else
      echo "yum -y install libicu-devel --disablerepo=epel"
      yum -y install libicu-devel --disablerepo=epel
    fi
  fi
  if [ "$(rpml libicu62-devel)" ]; then
    echo "yum -y swap libicu62-devel libicu-devel --enablerepo=remi"
    yum -y swap libicu62-devel libicu-devel --enablerepo=remi
  else
    if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
      echo "yum -y install libicu-devel --disablerepo=rpmforge,epel"
      yum -y install libicu-devel --disablerepo=rpmforge,epel
    else
      echo "yum -y install libicu-devel --disablerepo=epel"
      yum -y install libicu-devel --disablerepo=epel
    fi
  fi
fi
if [[ "$CENTOS_SIX" = '6' && -f /etc/yum.repos.d/remi.repo && -f /usr/bin/icu-config && "$(/usr/bin/icu-config --version| cut -d . -f1)" -lt '50' ]]; then
  # update centos 7 libicu 50.1 version to remi yum repo provided libicu 62.1 version
  echo "yum -y install libicu-last --enablerepo=remi"
  yum -y install libicu-last --enablerepo=remi
  echo "yum -y remove libicu-devel"
  yum -y remove libicu-devel
  echo "yum -y install libicu-last-devel --enablerepo=remi"
  yum -y install libicu-last-devel --enablerepo=remi
fi

if [[ "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    LIBDIR_LIBICU='lib64'
  else
    LIBDIR_LIBICU='lib'
  fi
  export ICU_CFLAGS='-I/usr/include'
  export ICU_LIBS="-L/usr/${LIBDIR_LIBICU} -licuio -licui18n -licuuc -licudata"
fi

if [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' ]]; then
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    LIBDIR_LIBICU='lib64'
  else
    LIBDIR_LIBICU='lib'
  fi
  if [[ "$CENTOS_NINE" = '9' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]]; then
      echo "yum -q -y install libicu libicu-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu libicu-devel --allowerasing --enablerepo=remi --disablerepo=epel
      if [[ ! -f /usr/bin/icu-config ]]; then
        yum -y install libicu-devel --enablerepo=remi --disablerepo=epel
      fi
      sar_call
  elif [[ "$CENTOS_EIGHT" = '8' && -f /etc/yum.repos.d/remi.repo && ! -f /etc/yum.repos.d/rpmforge.repo ]] &&
       { [[ -z "${CMM_PHP_SLOT:-}" ]] || ! rpm -q libicu-devel >/dev/null 2>&1; }; then
      # a PHP slot build reuses an installed libicu-devel; when this install replaces the
      # primary PHP's ICU headers package, phpslot reinstalls it after the slot build
      echo "yum -y install libicu libicu-devel --allowerasing --enablerepo=remi --disablerepo=epel"
      yum -y install libicu libicu-devel --allowerasing --enablerepo=remi --disablerepo=epel
      if [[ ! -f /usr/bin/icu-config ]]; then
        yum -y install libicu-devel --enablerepo=remi --disablerepo=epel
      fi
      sar_call
  fi
  export ICU_CFLAGS='-I/usr/include'
  export ICU_LIBS="-L/usr/${LIBDIR_LIBICU} -licuio -licui18n -licuuc -licudata"
fi

if [[ ! -f /usr/bin/pspell-config ]]; then
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
   yum -q -y install aspell aspell-devel --disablerepo=rpmforge,epel
   sar_call
  else
    yum -q -y install aspell aspell-devel --disablerepo=epel
    sar_call
  fi
fi

if [[ ! -f /usr/include/recode.h ]]; then
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
   yum -q -y install recode recode-devel --disablerepo=rpmforge,epel
   sar_call
  else
    yum -q -y install recode recode-devel --disablerepo=epel
    sar_call
  fi
fi

# Check if we need to upgrade libtidy for CentOS 7 + PHP 8.3+
if [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ "$PHPMUVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80300' ]]; then
  echo "CentOS 7 detected with PHP 8.3+ - requires libtidy 5.8.0 for compatibility"
  libtidy_centos7_install
  if [[ $? -ne 0 ]]; then
    echo "Error: Failed to install libtidy 5.8.0 from source"
    exit 1
  fi
elif [[ ! -f /usr/include/tidy.h ]]; then
  # Standard installation for other cases
  yum -q -y install libtidy libtidy-devel --disablerepo=rpmforge
  sar_call
fi

if [[ ! -d /usr/include/enchant ]] && [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]]; then
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    yum -q -y install enchant enchant-devel --disablerepo=rpmforge,epel
    sar_call
  else
    yum -q -y install enchant enchant-devel --disablerepo=epel
    sar_call
  fi
elif [[ ! -d /usr/include/enchant-2 && "$CENTOS_TEN" -eq '10' ]]; then
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    yum -q -y install enchant2 enchant2-devel --disablerepo=rpmforge,epel
    sar_call
  else
    yum -q -y install enchant2 enchant2-devel --disablerepo=epel
    sar_call
  fi
fi

# PHP 7.4 and older find only enchant 1.x (pkg-config enchant); PHP 8.0+ use enchant-2.
# EL10 ships only enchant2, so take enchant-devel 1.6 from EPEL, which installs beside
# enchant2-devel. Without it, build PHP 7.x without the enchant extension.
PHPENCHANTOPT=' --with-enchant'
if [[ "$CENTOS_TEN" -eq '10' && "${PHPVER_ID:-0}" -gt '0' && "$PHPVER_ID" -lt '80000' ]]; then
  if ! pkg-config --exists enchant; then
    yum -q -y install enchant-devel --enablerepo=epel
    sar_call
  fi
  if ! pkg-config --exists enchant; then
    PHPENCHANTOPT=' --without-enchant'
    echo "enchant 1.x not available: building PHP ${PHPVER_ID} without the enchant extension"
  fi
fi

if [[ ! -d /usr/include/net-snmp ]]; then
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    yum -q -y install net-snmp net-snmp-devel net-snmp-libs net-snmp-utils --disablerepo=rpmforge,epel
    sar_call
  else
    yum -q -y install net-snmp net-snmp-devel net-snmp-libs net-snmp-utils --disablerepo=epel
    sar_call
  fi
fi

if [[ ! -f /usr/include/expect.h ]] && [[ "$CENTOS_NINE" -ne '9' && "$CENTOS_TEN" -ne '10' ]]; then
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    yum -q -y install expect-devel --disablerepo=rpmforge,epel
    sar_call
  else
    yum -q -y install expect-devel --disablerepo=epel
    sar_call
  fi
fi

if [ "$PHPEMBED" == 'y' ]; then
  PHPEMBEDOPT=" --enable-embed=shared"
else
  PHPEMBEDOPT=""
fi

if [ "$PHPMSSQL" == 'y' ]; then
  MSSQLOPT=" --with-pdo-odbc=unixODBC,/usr"
else
  MSSQLOPT=""
fi

# Configure LDAP extension
# On CentOS 7 with custom OpenSSL, disable LDAP to avoid symbol conflicts
# System libldap.so is compiled against OpenSSL 1.0.2 which conflicts with custom OpenSSL 1.1.1w
# Ensure custom_config.inc is loaded to check PHP_CUSTOMSSL_FORCE
if [ -f "/etc/centminmod/custom_config.inc" ]; then
    source "/etc/centminmod/custom_config.inc"
elif [ -f "${SCRIPT_DIR}/inc/custom_config.inc" ]; then
    source "${SCRIPT_DIR}/inc/custom_config.inc"
fi

if [[ "$CENTOS_SEVEN" -eq '7' && "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
  echo "----------------------------------------------------------------------"
  echo "Disabling LDAP extension on CentOS 7 with custom OpenSSL"
  echo "System libldap.so compiled against OpenSSL 1.0.2 creates symbol conflicts"
  echo "To enable LDAP, set PHP_CUSTOMSSL_FORCE='n' or use system OpenSSL"
  echo "----------------------------------------------------------------------"
  LDAPOPT=""
elif [[ -f /usr/include/ldap.h ]]; then
  LDAPOPT=' --with-ldap --with-ldap-sasl'
else
  LDAPOPT=""
fi

# key on PHPVER_ID, the PHP being built; PHPMVER is the default PHP_VERSION, not a menu 5 target
if [[ "$PHPVER_ID" -ge '70000' ]]; then
  if [[ "$(rpm -ql libwebp | grep libwebp.so >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
    if [[ "$PHPVER_ID" -ge '70400' ]]; then
      LIBVPXOPT=' --with-webp'
    else
      LIBVPXOPT=' --with-webp-dir=/usr'
    fi
  else
    time yum${CACHESKIP} -y install libwebp libwebp-devel
    if [[ "$PHPVER_ID" -ge '70400' ]]; then
      LIBVPXOPT=' --with-webp'
    else
      LIBVPXOPT=' --with-webp-dir=/usr'
    fi
  fi
elif [[ "$PHPVER_ID" -ge '50500' && "$PHPVER_ID" -lt '70000' ]]; then
  if [[ -d /usr/include/vpx ]]; then
   LIBVPXOPT=" --with-vpx-dir=${PLIBDIR}"
  else
   if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
      time yum${CACHESKIP} -y install libvpx libvpx-devel --disablerepo=rpmforge,epel
      sar_call
    else
      time yum${CACHESKIP} -y install libvpx libvpx-devel --disablerepo=epel
      sar_call
    fi
   LIBVPXOPT=" --with-vpx-dir=${PLIBDIR}"
  fi
else
  LIBVPXOPT=''
fi

if [[ -f /usr/include/t1lib.h ]]; then
  TLIBOPT=" --with-t1lib=${PLIBDIR}"
else
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    time yum${CACHESKIP} -y install t1lib t1lib-devel --disablerepo=rpmforge,epel
    sar_call
  else
    time yum${CACHESKIP} -y install t1lib t1lib-devel --disablerepo=epel
    sar_call
  fi
  TLIBOPT=" --with-t1lib=${PLIBDIR}"
fi
 
if [ "$PHPPCNTL" == 'y' ]; then
  PCNTLOPT=" --enable-pcntl"
else
  PCNTLOPT=""
fi

if [ "$PHPINTL" == 'y' ]; then
  PHPINTLOPT=" --enable-intl"
else
  PHPINTLOPT=""
fi

if [ "$PHPRECODE" == 'y' ]; then
  RECODEOPT=" --with-recode"
else
  RECODEOPT=""
fi

# Configure SNMP extension
# On CentOS 7 with custom OpenSSL, disable SNMP to avoid symbol conflicts
# System libnetsnmp.so is compiled against OpenSSL 1.0.2 which conflicts with custom OpenSSL 1.1.1w
# Proactive scan confirmed: ldd /lib64/libnetsnmp.so shows libssl.so.10 dependency
# Ensure custom_config.inc is loaded to check PHP_CUSTOMSSL_FORCE
if [ -f "/etc/centminmod/custom_config.inc" ]; then
    source "/etc/centminmod/custom_config.inc"
elif [ -f "${SCRIPT_DIR}/inc/custom_config.inc" ]; then
    source "${SCRIPT_DIR}/inc/custom_config.inc"
fi

# PHP slot builds: re-apply the slot settings after the last custom_config.inc re-source
[[ -z "${CMM_PHP_SLOT:-}" ]] || php_slot_force_toggles || return 1

if [[ "$CENTOS_SEVEN" -eq '7' && "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
  echo "----------------------------------------------------------------------"
  echo "Disabling SNMP extension on CentOS 7 with custom OpenSSL"
  echo "System libnetsnmp.so compiled against OpenSSL 1.0.2 creates symbol conflicts"
  echo "Scan confirmed: ldd /lib64/libnetsnmp.so shows libssl.so.10 dependency"
  echo "To enable SNMP, set PHP_CUSTOMSSL_FORCE='n' or use system OpenSSL"
  echo "----------------------------------------------------------------------"
  SNMPOPT=""
elif [ "$PHPSNMP" == 'y' ]; then
  SNMPOPT=" --with-snmp"
else
  SNMPOPT=""
fi

if [ "$PHP_FTPEXT" == 'y' ]; then
  FTPEXTOPT="  --enable-ftp"
else
  FTPEXTOPT=""
fi

# let centmin.sh set PHPFINFO variable override the
# low memory CHECKLOWMEMPHP variable check
if [[ "$PHPFINFO_STANDALONE" = [yY] ]]; then
  PHPFINFO='y'
fi
if [[ "$PHPFINFO" = [yY] ]] && [[ "$CHECKLOWMEMPHP" = "1" && "$TOTALSWAPMEM" -ge '1023000' && "$PHPFINFO_STANDALONE" = [yY] ]]; then
  # PHPFINFO yes + low mem install + swap space enough = enable file info php extension
  FILEINFOOPT=" --disable-fileinfo"
elif [[ "$PHPFINFO" = [yY] ]] && [[ "$CHECKLOWMEMPHP" = "1" && "$TOTALSWAPMEM" -ge '1023000' && "$PHPFINFO_STANDALONE" = [nN] ]]; then
  # PHPFINFO yes + low mem install + swap space enough = enable file info php extension
  FILEINFOOPT=""
elif [[ "$PHPFINFO" = [yY] ]] && [[ "$CHECKLOWMEMPHP" != "1" && "$PHPFINFO_STANDALONE" = [yY] ]]; then
  # PHPFINFO yes + enough mem install = enable file info php extension
  FILEINFOOPT=" --disable-fileinfo"
elif [[ "$PHPFINFO" = [yY] ]] && [[ "$CHECKLOWMEMPHP" != "1" && "$PHPFINFO_STANDALONE" = [nN] ]]; then
  # PHPFINFO yes + enough mem install = enable file info php extension
  FILEINFOOPT=""
elif [[ "$PHPFINFO" = [yY] ]] && [[ "$CHECKLOWMEMPHP" = "1" && "$TOTALSWAPMEM" -lt '1023000' ]]; then
  # PHPFINFO yes + low mem install + low swap space = disable file info php extension
  FILEINFOOPT=" --disable-fileinfo"
elif [[ "$PHPFINFO" = [nN] ]]; then
  # PHPFINFO no
  FILEINFOOPT=" --disable-fileinfo"
fi

if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' || "$CENTOS_SIX" = '6' ]]; then

  if [[ "$POSTGRESQL" = [yY] ]]; then
    # to allow to persist on centmin mod code updates
    # create persistent config file at /etc/centminmod/custom_config.inc
    # and add to it the line:
    # POSTGRESQL=y
    postgresqlinstall
    local pgsql_prefix="/usr${PDOPGSQL_PHPVER:+/pgsql-$PDOPGSQL_PHPVER}"
    if [[ ! -x "$pgsql_prefix/bin/pg_config" ]]; then
      echo "Error: $pgsql_prefix/bin/pg_config is missing, PHP can not be built with POSTGRESQL='y'"
      return 1
    fi
    PDOPGSQL_OPT=" --with-pgsql=$pgsql_prefix --with-pdo-pgsql=$pgsql_prefix"
  else
    PDOPGSQL_OPT=""
  fi

  # (a PHP slot is PHP 7.2+, where mcrypt is not a configure option: its mcrypt PECL build adds
  # libmcrypt-devel at the installed libmcrypt's version through php_mcrypt_libs instead)
  if [[ -z "${CMM_PHP_SLOT:-}" ]] && [ ! -f /usr/bin/libmcrypt-config ]; then

    # double check mcrypt has been installed
    CHECKMCRYPT='libmcrypt libmcrypt-devel'
    
    declare -a arraysm
    arraysm=(${CHECKMCRYPT})
    
    for pkg in ${arraysm[@]}
    do
    echo Processing package: $pkg
    MCRYPTRPMCHECKS=`yum${CACHESKIP} -q list installed $pkg | awk '/Installed/ {print $1}' &>/dev/null`
    #echo $MCRYPTRPMCHECKS
            if [ "$MCRYPTRPMCHECKS" != 'Installed' ]; then
    echo "----------------------------------------------------------------------------------"
    cecho "Installing $pkg" $boldyellow
    echo "----------------------------------------------------------------------------------"
            time $YUMDNFBIN${CACHESKIP} -q -y install $pkg${DISABLEREPO_DNF}
            # time $YUMDNFBIN${CACHESKIP} -q list $pkg
    echo "----------------------------------------------------------------------------------"
            fi
    done
  fi

  if [[ ! -f /usr/bin/xml2-config ]]; then

    # double check libxml2 has been installed
    CHECKXML='libxml2-devel'
    
    declare -a arraysxml
    arraysxml=(${CHECKXML})
    
    for pkgx in ${arraysxml[@]}
    do
    echo Processing package: $pkgx
    XMLRPMCHECKS=`yum${CACHESKIP} -q list installed $pkgx | awk '/Installed/ {print $1}' &>/dev/null`
    #echo $XMLRPMCHECKS
            if [ "$XMLRPMCHECKS" != 'Installed' ]; then
    echo "----------------------------------------------------------------------------------"
    cecho "Installing $pkgx" $boldyellow
    echo "----------------------------------------------------------------------------------"
            time $YUMDNFBIN${CACHESKIP} -q -y install $pkgx${DISABLEREPO_DNF}
            # time $YUMDNFBIN${CACHESKIP} -q list $pkgx
    echo "----------------------------------------------------------------------------------"
            fi
    done
  fi  

fi

# Preserve the existing one-CPU policy and report an unfulfilled explicit replay.
if [[ "$PHP_PGO" = [yY] && "${PHP_PGO_TRAINER:-legacy}" != legacy && "$PHP_PGO_ALWAYS" != [yY] ]] &&
   [[ "$(grep -c processor /proc/cpuinfo)" -lt 2 ]]; then
  php_trainer_error 'FPM replay requires two CPUs or the existing PHP_PGO_ALWAYS override'
  return 1
fi

# set_intelflags
if [[ "$(grep -c "processor" /proc/cpuinfo)" -lt '2' ]] && [[ "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  # Enable faster clang compiler for PHP if less than 2 cpu threads
  # CLANG_PHP='y'

  # Disable PGO if less than 2 cpu threads
  PHP_PGO='n'

  # Disable php intel optimisation flags if less than 2 cpu threads
  # detected due to being very very slow for php compile times
  GCCINTEL_PHP='y'
elif [[ "$(grep -c "processor" /proc/cpuinfo)" -lt '2' ]]; then
  # Enable faster clang compiler for PHP if less than 2 cpu threads
  # CLANG_PHP='y'

  # Disable PGO if less than 2 cpu threads
  PHP_PGO='n'

  # Disable php intel optimisation flags if less than 2 cpu threads
  # detected due to being very very slow for php compile times
  GCCINTEL_PHP='n'
elif [[ "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  # Enable faster clang compiler for PHP if less than 2 cpu threads
  # CLANG_PHP='y'

  # Disable PGO if less than 2 cpu threads
  # PHP_PGO='n'

  # Disable php intel optimisation flags if less than 2 cpu threads
  # detected due to being very very slow for php compile times
  GCCINTEL_PHP='y'
fi
if [[ "$PHP_PGO_ALWAYS" = [yY] ]]; then
  # override above greater than 2 cpu only PHP PGO enabling
  # so when PHP_PGO_ALWAYS='y' set, you can even do PHP PGO
  # compilations when you have 1 cpu detected
  PHP_PGO='y'
fi

if [[ "$CLANG_PHP" = [yY] ]]; then
    # EL8+ installers no longer preinstall clang
    if [[ "$CENTOS_SIX" = '6' && ! -f /usr/bin/clang ]] || [[ "$CENTOS_SEVEN" = '7' && ! -f /bin/clang ]] || [[ ( "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ) && ! -f /usr/bin/clang ]]; then
        time $YUMDNFBIN -q -y install clang clang-devel${DISABLEREPO_DNF}
    fi
    if [[ "$GCCINTEL_PHP" = [yY] ]]; then
      CPUVENDOR=$(cat /proc/cpuinfo | awk '/vendor_id/ {print $3}' | sort -u | head -n1)
      if [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' ]]; then
        CCM=64
        PHP_MTUNEOPT="-m${CCM} -mtune=native"
      else
        CCM=""
        PHP_MTUNEOPT=""
      fi
    fi
  # ccache compiler has some initial overhead for compiles but speeds up subsequent
  # recompiles. however on initial install ccache has no benefits, so for initial
  # centmin mod install disabling ccache will in theory speed up first time installs
  if [[ "$INITIALINSTALL" != [yY] ]]; then    
      export CC="ccache /usr/bin/clang ${PHP_MTUNEOPT}"
      export CXX="ccache /usr/bin/clang++ ${PHP_MTUNEOPT}"
      export CCACHE_CPP2=yes
      # PLACEHOLDER FOR CLAGS FOR PHP
      # CFLAGS=
    else
      export CC="/usr/bin/clang ${PHP_MTUNEOPT}"
      export CXX="/usr/bin/clang++ ${PHP_MTUNEOPT}"
      # export CCACHE_CPP2=yes
      # PLACEHOLDER FOR CLAGS FOR PHP
      # CFLAGS=
    fi      
else
  # ccache compiler has some initial overhead for compiles but speeds up subsequent
  # recompiles. however on initial install ccache has no benefits, so for initial
  # centmin mod install disabling ccache will in theory speed up first time installs
  if [[ "$INITIALINSTALL" != [yY] ]]; then
      export CC="ccache gcc"
      export CXX="ccache g++"
      export CCACHE_CPP2=yes
      # PLACEHOLDER FOR CLAGS FOR PHP
      # CFLAGS=
  else
      export CC="gcc"
      export CXX="g++"
      # export CCACHE_CPP2=yes
      # PLACEHOLDER FOR CLAGS FOR PHP
      # CFLAGS=
    fi
fi

enable_php_debug_steps

if [[ "$GCCINTEL_PHP" = [yY] ]]; then
  if [[ "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]] && [[ "$CLANG_PHP" != [yY] ]]; then
    enable_gcc_toolset15 || { PHPCONFIGURE_ERR=1; return 1; }
  else
  CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
  # ensure devtoolset-7 and devtoolset-8 and devtoolset-9 are installed

  if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$CENTOS_EIGHT" -eq '8' ]] && [[ "$DEVTOOLSETFIFTTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
      yum -y install gcc-toolset-${GCC_TOOLSET_VER}-gcc gcc-toolset-${GCC_TOOLSET_VER}-gcc-c++ gcc-toolset-${GCC_TOOLSET_VER}-binutils
  fi
  if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$CENTOS_EIGHT" -eq '8' ]] && [[ "$DEVTOOLSETFOURTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
      yum -y install gcc-toolset-14-annobin-annocheck gcc-toolset-14-annobin-docs.noarch gcc-toolset-14-annobin-plugin-gcc gcc-toolset-14-binutils gcc-toolset-14-binutils-devel gcc-toolset-14-dwz gcc-toolset-14-gcc gcc-toolset-14-gcc-c++ gcc-toolset-14-gcc-gfortran gcc-toolset-14-libasan-devel gcc-toolset-14-libatomic-devel gcc-toolset-14-libgccjit gcc-toolset-14-libgccjit-devel gcc-toolset-14-libitm-devel gcc-toolset-14-liblsan-devel gcc-toolset-14-libquadmath-devel gcc-toolset-14-libstdc++-devel gcc-toolset-14-libtsan-devel gcc-toolset-14-libubsan-devel gcc-toolset-14-runtime --skip-broken
  fi
  if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$CENTOS_EIGHT" -eq '8' ]] && [[ "$DEVTOOLSETTHIRTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
      yum -y install gcc-toolset-13-annobin-annocheck gcc-toolset-13-annobin-docs.noarch gcc-toolset-13-annobin-plugin-gcc gcc-toolset-13-binutils gcc-toolset-13-binutils-devel gcc-toolset-13-dwz gcc-toolset-13-gcc gcc-toolset-13-gcc-c++ gcc-toolset-13-gcc-gfortran gcc-toolset-13-gdb gcc-toolset-13-libasan-devel gcc-toolset-13-libatomic-devel gcc-toolset-13-libgccjit gcc-toolset-13-libgccjit-devel gcc-toolset-13-libgccjit-docs gcc-toolset-13-libitm-devel gcc-toolset-13-liblsan-devel gcc-toolset-13-libquadmath-devel gcc-toolset-13-libstdc++-devel gcc-toolset-13-libtsan-devel gcc-toolset-13-libubsan-devel gcc-toolset-13-runtime --skip-broken
  fi
  if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$CENTOS_EIGHT" -eq '8' ]] && [[ "$DEVTOOLSETTWELVE" = [yY] && ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
      yum -y install gcc-toolset-12-annobin-annocheck gcc-toolset-12-annobin-docs.noarch gcc-toolset-12-annobin-plugin-gcc gcc-toolset-12-binutils gcc-toolset-12-binutils-devel gcc-toolset-12-dwz gcc-toolset-12-gcc gcc-toolset-12-gcc-c++ gcc-toolset-12-gcc-gfortran gcc-toolset-12-gdb gcc-toolset-12-libasan-devel gcc-toolset-12-libatomic-devel gcc-toolset-12-libgccjit gcc-toolset-12-libgccjit-devel gcc-toolset-12-libgccjit-docs gcc-toolset-12-libitm-devel gcc-toolset-12-liblsan-devel gcc-toolset-12-libquadmath-devel gcc-toolset-12-libstdc++-devel gcc-toolset-12-libtsan-devel gcc-toolset-12-libubsan-devel gcc-toolset-12-runtime --skip-broken
  fi
  if [[ "$CENTOSVER_NUMERIC" -ge '87' && "$CENTOS_EIGHT" -eq '8' ]] && [[ "$DEVTOOLSETTWELVE" = [yY] && ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
      yum -y install gcc-toolset-12-annobin-annocheck gcc-toolset-12-annobin-docs.noarch gcc-toolset-12-annobin-plugin-gcc gcc-toolset-12-binutils gcc-toolset-12-binutils-devel gcc-toolset-12-dwz gcc-toolset-12-gcc gcc-toolset-12-gcc-c++ gcc-toolset-12-gcc-gfortran gcc-toolset-12-gdb gcc-toolset-12-libasan-devel gcc-toolset-12-libatomic-devel gcc-toolset-12-libgccjit gcc-toolset-12-libgccjit-devel gcc-toolset-12-libgccjit-docs gcc-toolset-12-libitm-devel gcc-toolset-12-liblsan-devel gcc-toolset-12-libquadmath-devel gcc-toolset-12-libstdc++-devel gcc-toolset-12-libtsan-devel gcc-toolset-12-libubsan-devel gcc-toolset-12-runtime --skip-broken
  fi
  if [[ "$CENTOS_EIGHT" -eq '8' ]] && [[ "$DEVTOOLSETELEVEN" = [yY] && ! -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
      yum -y install gcc-toolset-11-runtime gcc-toolset-11-toolchain gcc-toolset-11-binutils gcc-toolset-11-binutils-devel gcc-toolset-11-gcc gcc-toolset-11-gcc-c++ gcc-toolset-11-libatomic-devel gcc-toolset-11-libstdc++-devel gcc-toolset-11-ltrace gcc-toolset-11-make gcc-toolset-11-make-devel gcc-toolset-11-annobin-plugin-gcc gcc-toolset-11-annobin-annocheck gcc-toolset-11-gdb gcc-toolset-11-dwz gcc-toolset-11-elfutils gcc-toolset-11-elfutils-devel gcc-toolset-11-elfutils-libs gcc-toolset-11-strace gcc-toolset-11-gcc-gfortran gcc-toolset-11-elfutils-libelf gcc-toolset-11-elfutils-libelf-devel gcc-toolset-11-libasan-devel gcc-toolset-11-libgccjit-devel gcc-toolset-11-libitm-devel gcc-toolset-11-liblsan-devel gcc-toolset-11-libquadmath-devel gcc-toolset-11-libtsan-devel gcc-toolset-11-libubsan-devel gcc-toolset-11-elfutils-debuginfod-client gcc-toolset-11-elfutils-debuginfod-client-devel gcc-toolset-11-elfutils-libs gcc-toolset-11-annobin-docs gcc-toolset-11-libgccjit gcc-toolset-11-libgccjit-devel gcc-toolset-11-libgccjit-docs --skip-broken
  fi
  if [[ "$CENTOS_EIGHT" -eq '8' ]] && [[ "$DEVTOOLSETTEN" = [yY] && ! -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
      yum -y install gcc-toolset-10-binutils gcc-toolset-10-gcc gcc-toolset-10-gcc-c++
  fi
  if [[ "$CENTOS_EIGHT" -eq '8' ]] && [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
      yum -y install gcc-toolset-9-binutils gcc-toolset-9-gcc gcc-toolset-9-gcc-c++
  fi
  if [[ "$CENTOSVER_NUMERIC" -ge '87' && "$DEVTOOLSETTWELVE" = [yY] && ! -f /opt/rh/devtoolset-12/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-12/root/usr/bin/g++ ]]; then
      scl_install
  elif [[ "$DEVTOOLSETELEVEN" = [yY] && ! -f /opt/rh/devtoolset-11/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
      scl_install
  elif [[ "$DEVTOOLSETTEN" = [yY] && ! -f /opt/rh/devtoolset-10/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
      scl_install
  elif [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
      scl_install
  elif [[ "$DEVTOOLSETEIGHT" = [yY] && ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
      scl_install
  elif [[ "$DEVTOOLSETSEVEN" = [yY] && ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
      scl_install
  fi

  # PGO PHP7 on CentOS 6 might have GCC too old 4.4.7 so use devtoolset=3 GCC 4.9
  # initial php install
  if [[ "$PHP_PGO_CENTOSSIX" = [yY] && "$PHP_PGO" = [yY] && "$PHPMVER" > 7 ]] || [[ "$CENTOS_SIX" = '6' && "$PHPMVER" = '8.0' ]] || [[ "$CENTOS_SIX" = '6' && "$PHPVER_ID" -ge '80000' ]] || [[ "$CENTOS_SIX" = '6' && "$PHPMVER" = '7.4' ]] || [[ "$CENTOS_SIX" = '6' && "$PHPMVER" = '7.3' ]] || [[ "$CENTOS_SIX" = '6' && "$DEVTOOLSET_PHP" = [yY] ]]; then
    if [[ "$CENTOS_SIX" = '6' ]]; then
      if [[ ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        scl_install
        source /opt/rh/devtoolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-9/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-9/root/usr/bin/g++"
      elif [[ -f /opt/rh/devtoolset-9/root/usr/bin/gcc || -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-9/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-9/root/usr/bin/g++"
      elif [[ ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        scl_install
        source /opt/rh/devtoolset-8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-8/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-8/root/usr/bin/g++"
      elif [[ -f /opt/rh/devtoolset-8/root/usr/bin/gcc || -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-8/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-8/root/usr/bin/g++"
      elif [[ ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        scl_install
        source /opt/rh/devtoolset-7/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-7/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-7/root/usr/bin/g++"
      elif [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        scl_install
        source /opt/rh/devtoolset-7/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-7/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-7/root/usr/bin/g++"
      elif [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-6/enable
        scl_install
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-6/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-6/root/usr/bin/g++"
      elif [[ -f /opt/rh/devtoolset-4/root/usr/bin/gcc && -f /opt/rh/devtoolset-4/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-4/enable
        scl_install
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-4/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-4/root/usr/bin/g++"
      fi
    fi
  fi

  # php upgrades
  if [[ "$PHP_PGO_CENTOSSIX" = [yY] && "$PHP_PGO" = [yY] && "$PHPMUVER" > 7 ]] || [[ "$CENTOS_SIX" = '6' && "$PHPMUVER" = '8.0' ]] || [[ "$CENTOS_SIX" = '6' && "$PHPVER_ID" -ge '80000' ]] || [[ "$CENTOS_SIX" = '6' && "$PHPMUVER" = '7.4' ]] || [[ "$CENTOS_SIX" = '6' && "$PHPMUVER" = '7.3' ]] || [[ "$CENTOS_SIX" = '6' && "$DEVTOOLSET_PHP" = [yY] ]]; then
    if [[ "$CENTOS_SIX" = '6' ]]; then
      if [[ ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        scl_install
        source /opt/rh/devtoolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-9/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-9/root/usr/bin/g++"
      elif [[ -f /opt/rh/devtoolset-9/root/usr/bin/gcc || -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-9/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-9/root/usr/bin/g++"
      elif [[ ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        scl_install
        source /opt/rh/devtoolset-8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-8/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-8/root/usr/bin/g++"
      elif [[ -f /opt/rh/devtoolset-8/root/usr/bin/gcc || -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-8/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-8/root/usr/bin/g++"
      elif [[ ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        scl_install
        source /opt/rh/devtoolset-7/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-7/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-7/root/usr/bin/g++"
      elif [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        scl_install
        source /opt/rh/devtoolset-7/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-7/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-7/root/usr/bin/g++"
      elif [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-6/enable
        scl_install
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-6/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-6/root/usr/bin/g++"
      elif [[ -f /opt/rh/devtoolset-4/root/usr/bin/gcc && -f /opt/rh/devtoolset-4/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-4/enable
        scl_install
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache /opt/rh/devtoolset-4/root/usr/bin/gcc"
        export CXX="ccache /opt/rh/devtoolset-4/root/usr/bin/g++"
      fi
    fi
  fi

  # CentOS 8
  # initial php install
  if [[ "$CENTOS_EIGHT" = '8' && "$PHP_PGO" = [yY] && "$PHPMVER" > 7 ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMVER" = '8.4' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMVER" = '8.3' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMVER" = '8.2' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMVER" = '8.1' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMVER" = '8.0' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPVER_ID" -ge '80000' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMVER" = '7.4' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMVER" = '7.3' ]] || [[ "$CENTOS_EIGHT" = '8' && "$DEVTOOLSET_PHP" = [yY] ]]; then
    CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
    # if devtoolset-4 gcc and g++ exist use then instead of system versions regardless of CentOS version
    if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFIFTTEEN" = [yY] && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        enable_gcc_toolset15 || return 1
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++${GCC_TOOLSET_CXXSTD}"
        else
          export CC="/opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++${GCC_TOOLSET_CXXSTD}"
        fi
        echo "EL 8.9 set gcc ${GCC_TOOLSET_VER}"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFOURTEEN" = [yY] && -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-14/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-14/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-14/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-14/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-14/root/usr/bin/g++"
        fi
        echo "EL 8.9 set gcc-toolset-14"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTHIRTEEN" = [yY] && -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-13/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-13/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-13/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-13/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-13/root/usr/bin/g++"
        fi
        echo "EL 8.9 set gcc-toolset-13"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-12/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++"
        fi
        echo "EL 8.9 set gcc-toolset-12"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '87' && "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-12/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++"
        fi
        echo "EL 8.7 set gcc-toolset-12"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch'
        source /opt/rh/gcc-toolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-11/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-11/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-11/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-11/root/usr/bin/g++"
        fi
        echo "centos 8 set gcc-toolset-11"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch'
        source /opt/rh/gcc-toolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-10/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-10/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-10/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-10/root/usr/bin/g++"
        fi
        echo "centos 8 set gcc-toolset-10"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch'
        source /opt/rh/gcc-toolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-9/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-9/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-9/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-9/root/usr/bin/g++"
        fi
        echo "centos 8 set gcc-toolset-9"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETEIGHT" = [yY] && "$CENTOS_EIGHT" = '8' ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch'
        which gcc
        which g++
        unset CC
        unset CXX
        echo $CC
        echo $CXX
    fi
  fi

  # CentOS 7 use devtoolset-4 GCC 5.2 if it's detected
  # initial php install
  if [[ "$CENTOS_SEVEN" = '7' && "$PHP_PGO" = [yY] && "$PHPMVER" > 7 ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMVER" = '8.3' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMVER" = '8.2' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMVER" = '8.1' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMVER" = '8.0' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPVER_ID" -ge '80000' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMVER" = '7.4' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMVER" = '7.3' ]] || [[ "$CENTOS_SEVEN" = '7' && "$DEVTOOLSET_PHP" = [yY] ]]; then
    # if devtoolset-4 gcc and g++ exist use then instead of system versions regardless of CentOS version
    if [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/devtoolset-11/root/usr/bin/gcc && -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-11/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-11/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-11/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-11/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-11"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/devtoolset-10/root/usr/bin/gcc && -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-array-bounds -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-10/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-10/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-10/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-10/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-10"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
      source /opt/gcc9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        export CC="ccache gcc"
        export CXX="ccache g++"
      else
        export CC="gcc"
        export CXX="g++"
      fi
    elif [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
      DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
      source /opt/gcc8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        export CC="ccache gcc"
        export CXX="ccache g++"
      else
        export CC="gcc"
        export CXX="g++"
      fi
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-9/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-9/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-9/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-9/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-9"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-8/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-8/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-8/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-8/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-8"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-7/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-7/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-7/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-7/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-7/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-7"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-6/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-6/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-6/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-6/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-6/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-6"
        echo $CC
        echo $CXX
    elif [[ -f /opt/rh/devtoolset-4/root/usr/bin/gcc && -f /opt/rh/devtoolset-4/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-4/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-4/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-4/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-4/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-4/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-4"
        echo $CC
        echo $CXX
    fi
  fi

  # php upgrades
  if [[ "$CENTOS_EIGHT" = '8' && "$PHP_PGO" = [yY] && "$PHPMUVER" > 7 ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMUVER" = '8.4' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMUVER" = '8.3' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMUVER" = '8.2' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMUVER" = '8.1' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMUVER" = '8.0' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPVER_ID" -ge '80000' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMUVER" = '7.4' ]] || [[ "$CENTOS_EIGHT" = '8' && "$PHPMUVER" = '7.3' ]] || [[ "$CENTOS_EIGHT" = '8' && "$DEVTOOLSET_PHP" = [yY] ]]; then
    CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
    # if devtoolset-4 gcc and g++ exist use then instead of system versions regardless of CentOS version
    if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFIFTTEEN" = [yY] && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        enable_gcc_toolset15 || return 1
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++${GCC_TOOLSET_CXXSTD}"
        else
          export CC="/opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++${GCC_TOOLSET_CXXSTD}"
        fi
        echo "EL 8.9 set gcc ${GCC_TOOLSET_VER}"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFOURTEEN" = [yY] && -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-14/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-14/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-14/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-14/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-14/root/usr/bin/g++"
        fi
        echo "EL 8.9 set gcc-toolset-14"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTHIRTEEN" = [yY] && -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-13/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-13/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-13/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-13/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-13/root/usr/bin/g++"
        fi
        echo "EL 8.9 set gcc-toolset-13"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-12/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++"
        fi
        echo "EL 8.9 set gcc-toolset-12"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '87' && "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-12/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++"
        fi
        echo "EL 8.7 set gcc-toolset-12"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch'
        source /opt/rh/gcc-toolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-11/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-11/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-11/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-11/root/usr/bin/g++"
        fi
        echo "centos 8 set gcc-toolset-11"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch'
        source /opt/rh/gcc-toolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-10/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-10/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-10/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-10/root/usr/bin/g++"
        fi
        echo "centos 8 set gcc-toolset-10"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch'
        source /opt/rh/gcc-toolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-9/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-9/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-9/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-9/root/usr/bin/g++"
        fi
        echo "centos 8 set gcc-toolset-9"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETEIGHT" = [yY] && "$CENTOS_EIGHT" = '8' ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch'
        which gcc
        which g++
        unset CC
        unset CXX
        echo $CC
        echo $CXX
    fi
  fi

  # php install & upgrades for el9's GCC 11 defaults
  if [[ "$CENTOS_NINE" -eq '9' ]]; then
    CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
    if [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFIFTTEEN" = [yY] && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        enable_gcc_toolset15 || return 1
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++${GCC_TOOLSET_CXXSTD}"
        else
          export CC="/opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++${GCC_TOOLSET_CXXSTD}"
        fi
        echo "EL 9.3 set gcc ${GCC_TOOLSET_VER}"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFOURTEEN" = [yY] && -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-14/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-14/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-14/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-14/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-14/root/usr/bin/g++"
        fi
        echo "EL 9.3 set gcc-toolset-14"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETTHIRTEEN" = [yY] && -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-13/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-13/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-13/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-13/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-13/root/usr/bin/g++"
        fi
        echo "EL 9.3 set gcc-toolset-13"
        echo $CC
        echo $CXX
    elif [[ "$CENTOSVER_NUMERIC" -ge '91' && "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        source /opt/rh/gcc-toolset-12/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++"
        else
          export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc"
          export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++"
        fi
        echo "EL 9.1 set gcc-toolset-12"
        echo $CC
        echo $CXX
    else
        CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        which gcc
        which g++
        unset CC
        unset CXX
        echo "el9 set default GCC 11 settings for PHP compilations"
        echo $CC
        echo $CXX
    fi
  fi

  # php install & upgrades for el10's GCC 14 defaults
  if [[ "$CENTOS_TEN" -eq '10' ]]; then
    CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
    if [[ "$CENTOSVER_NUMERIC" -ge '100' && "$DEVTOOLSETFOURTEEN" = [yY] && -f /usr/bin/gcc && -f /usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-error=cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /usr/bin/gcc"
          export CXX="ccache /usr/bin/g++"
        else
          export CC="/usr/bin/gcc"
          export CXX="/usr/bin/g++"
        fi
        echo "EL 10.0 set GCC 14"
        echo $CC
        echo $CXX
    fi
  fi

  if [[ "$CENTOS_SEVEN" = '7' && "$PHP_PGO" = [yY] && "$PHPMUVER" > 7 ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMUVER" = '8.3' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMUVER" = '8.2' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMUVER" = '8.1' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMUVER" = '8.0' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPVER_ID" -ge '80000' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMUVER" = '7.4' ]] || [[ "$CENTOS_SEVEN" = '7' && "$PHPMUVER" = '7.3' ]] || [[ "$CENTOS_SEVEN" = '7' && "$DEVTOOLSET_PHP" = [yY] ]]; then
    # if devtoolset-4 gcc and g++ exist use then instead of system versions regardless of CentOS version
    if [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/devtoolset-11/root/usr/bin/gcc && -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-11/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-11/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-11/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-11/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-11"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/devtoolset-10/root/usr/bin/gcc && -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-array-bounds -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-10/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-10/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-10/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-10/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-10"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
      source /opt/gcc9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        export CC="ccache gcc"
        export CXX="ccache g++"
      else
        export CC="gcc"
        export CXX="g++"
      fi
    elif [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
      DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
      source /opt/gcc8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        export CC="ccache gcc"
        export CXX="ccache g++"
      else
        export CC="gcc"
        export CXX="g++"
      fi
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-stringop-overflow'
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-9/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-9/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-9/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-9/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-9"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-8/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-8/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-8/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-8/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-8"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        GENERAL_DEVTOOLSETGCC='y'
        DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
        DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
        source /opt/rh/devtoolset-7/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-7/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-7/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-7/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-7/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-7"
        echo $CC
        echo $CXX
    elif [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-6/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-6/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-6/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-6/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-6/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-6"
        echo $CC
        echo $CXX
    elif [[ -f /opt/rh/devtoolset-4/root/usr/bin/gcc && -f /opt/rh/devtoolset-4/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-4/enable
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache /opt/rh/devtoolset-4/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-4/root/usr/bin/g++"
        else
          export CC="/opt/rh/devtoolset-4/root/usr/bin/gcc"
          export CXX="/opt/rh/devtoolset-4/root/usr/bin/g++"
        fi
        echo "centos 7 set devtoolset-4"
        echo $CC
        echo $CXX
    fi
  fi

  if [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$PHP_LTO" = [yY] ]]; then
    # if [[ -f /opt/rh/devtoolset-11/enable && "$DEVTOOLSETELEVEN" = [yY] ]] && [[ "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETELEVEN='y'
    #   DEVTOOLSETTEN='n'
    #   DEVTOOLSETNINE='n'
    #   DEVTOOLSETEIGHT='n'
    #   DEVTOOLSETSEVEN='n'    
    # elif [[ -f /opt/rh/gcc-toolset-11/enable && "$DEVTOOLSETELEVEN" = [yY] ]] && [[ "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETTEN='y'
    #   DEVTOOLSETNINE='n'
    #   DEVTOOLSETEIGHT='n'
    #   DEVTOOLSETSEVEN='n'
    # elif [[ -f /opt/rh/gcc-toolset-10/enable && "$DEVTOOLSETTEN" = [yY] ]] && [[ "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETTEN='y'
    #   DEVTOOLSETNINE='n'
    #   DEVTOOLSETEIGHT='n'
    #   DEVTOOLSETSEVEN='n'
    # elif [[ -f /opt/rh/gcc-toolset-9/enable && "$DEVTOOLSETNINE" = [yY] ]] && [[ "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETTEN='n'
    #   DEVTOOLSETNINE='y'
    #   DEVTOOLSETEIGHT='n'
    #   DEVTOOLSETSEVEN='n'
    # elif [[ -f /opt/rh/devtoolset-10/enable && "$DEVTOOLSETTEN" = [yY] ]] && [[ "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETTEN='y'
    #   DEVTOOLSETNINE='n'
    #   DEVTOOLSETEIGHT='n'
    #   DEVTOOLSETSEVEN='n'
    # elif [[ -f /opt/gcc9/enable && "$DEVTOOLSETNINE" = [yY] ]] && [[ "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETELEVEN='n'
    #   DEVTOOLSETTEN='n'
    #   DEVTOOLSETNINE='y'
    #   DEVTOOLSETEIGHT='n'
    #   DEVTOOLSETSEVEN='n'
    # elif [[ ! -f /opt/gcc9/enable || "$DEVTOOLSETNINE" != [yY] ]] && [[ "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETELEVEN='n'
    #   DEVTOOLSETTEN='n'
    #   DEVTOOLSETNINE='n'
    #   DEVTOOLSETEIGHT='y'
    #   DEVTOOLSETSEVEN='n'
    # elif [[ -f /opt/rh/devtoolset-9/enable && "$DEVTOOLSETNINE" = [yY] ]] && [[ "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETELEVEN='n'
    #   DEVTOOLSETTEN='n'
    #   DEVTOOLSETNINE='y'
    #   DEVTOOLSETEIGHT='n'
    #   DEVTOOLSETSEVEN='n'
    # elif [[ ! -f /opt/rh/devtoolset-9/enable || "$DEVTOOLSETNINE" != [yY] ]] && [[ "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETELEVEN='n'
    #   DEVTOOLSETTEN='n'
    #   DEVTOOLSETNINE='n'
    #   DEVTOOLSETEIGHT='y'
    #   DEVTOOLSETSEVEN='n'
    # elif [[ "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
    #   DEVTOOLSETEIGHT='y'
    #   DEVTOOLSETSEVEN='n'
    # else
    #   DEVTOOLSETEIGHT='y'
    #   DEVTOOLSETSEVEN='y'
    # fi
    if [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
      source /opt/gcc9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    elif [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
      DEVTOOLSETPHP_EXTRAFLAGS=" -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch"
      source /opt/gcc8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    elif [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/devtoolset-11/root/usr/bin/gcc && -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/devtoolset-11/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/devtoolset-11/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/devtoolset-11/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETFIFTTEEN" = [yY] && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      enable_gcc_toolset15 || return 1
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++${GCC_TOOLSET_CXXSTD}"
    elif [[ "$DEVTOOLSETFOURTEEN" = [yY] && -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/gcc-toolset-14/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/gcc-toolset-14/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/gcc-toolset-14/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETTHIRTEEN" = [yY] && -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/gcc-toolset-13/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/gcc-toolset-13/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/gcc-toolset-13/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/gcc-toolset-12/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/gcc-toolset-11/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/gcc-toolset-11/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/gcc-toolset-11/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/gcc-toolset-10/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/gcc-toolset-10/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/gcc-toolset-10/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-array-bounds -Wno-stringop-overread -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/gcc-toolset-9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/gcc-toolset-9/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/gcc-toolset-9/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/devtoolset-10/root/usr/bin/gcc && -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-array-bounds -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/devtoolset-10/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/devtoolset-10/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/devtoolset-10/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-missing-profile -Wno-pointer-to-int-cast -Wno-error=strict-prototypes -Wno-attribute-warning -Wno-enum-int-mismatch -Wno-stringop-overflow'
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/devtoolset-9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/devtoolset-9/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/devtoolset-9/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/devtoolset-8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/devtoolset-8/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/devtoolset-8/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
      GENERAL_DEVTOOLSETGCC='y'
      DEVTOOLSETPHP_FALLTHROUGH=" -Wimplicit-fallthrough=0"
      DEVTOOLSETPHP_EXTRAFLAGS=' -fcode-hoisting'
      source /opt/rh/devtoolset-7/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/devtoolset-7/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/devtoolset-7/root/usr/bin/g++"
    elif [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache /opt/rh/devtoolset-6/root/usr/bin/gcc"
      export CXX="ccache /opt/rh/devtoolset-6/root/usr/bin/g++"
      echo "centos 7 set devtoolset-6"
      echo $CC
      echo $CXX
    fi
  fi

  fi

  # intel specific
  CPUVENDOR=$(cat /proc/cpuinfo | awk '/vendor_id/ {print $3}' | sort -u | head -n1)
  SSECHECK=$(gcc -c -Q -march=native --help=target | awk '/  -msse/ {print $2}' | head -n1)
  CPU_MARCH=$(gcc -c -Q -march=native --help=target | awk '/  -march/ {print $2}' | head -n1 )
  CPUMODELNO=$(grep -v 'model name' /proc/cpuinfo | awk -F ": " '/model/ {print $2}' | uniq)
  CPUSTEPPING=$(awk -F ": " '/stepping/ {print $2}' /proc/cpuinfo | uniq)
  SSEFOURTWOCHECK=$(grep -o sse4_2 /proc/cpuinfo | sort -u | wc -l)
  MARCHCHECK=$(gcc -c -Q -march=native --help=target | awk '/  -march=/ {print $2}' | head -n1)
  # gcc --version | tee ${CENTMINLOGDIR}/gcc_php_native.log
  # gcc -c -Q -march=native --help=target | grep -E '\[enabled\]|mtune|march|mfpmath' | tee -a ${CENTMINLOGDIR}/gcc_php_native.log

  echo
echo "gcc -c -Q -march=native${PHPEXTRA_CFLAGS} --help=target | grep -E 'mtune|mprefer-vector-width|march|msse|msse2|msse2avx|msse3|mavx|msse4|mssse3|mpclmul' | tee ${CENTMINLOGDIR}/gcc_php_native.log"
gcc -c -Q -march=native${PHPEXTRA_CFLAGS} --help=target | grep -E 'mtune|mprefer-vector-width|march|msse|msse2|msse2avx|msse3|mavx|msse4|mssse3|mpclmul' | tee "${CENTMINLOGDIR}/gcc_php_native.log"
echo
echo "gcc -c -Q -march=${march_flag}${PHPEXTRA_CFLAGS} --help=target | grep -E 'mtune|mprefer-vector-width|march|msse|msse2|msse2avx|msse3|mavx|msse4|mssse3|mpclmul' | tee ${CENTMINLOGDIR}/gcc_php_x86-64.log"
gcc -c -Q -march=${march_flag}${PHPEXTRA_CFLAGS} --help=target | grep -E 'mtune|mprefer-vector-width|march|msse|msse2|msse2avx|msse3|mavx|msse4|mssse3|mpclmul' | tee "${CENTMINLOGDIR}/gcc_php_x86-64.log"

  echo
  diff -y --suppress-common-lines ${CENTMINLOGDIR}/gcc_php_native.log ${CENTMINLOGDIR}/gcc_php_x86-64.log | tee ${CENTMINLOGDIR}/gcc_php_diff_native-vs-x86-64.log
  \cp -a "${CENTMINLOGDIR}/gcc_php_native.log" "${CENTMINLOGDIR}/gcc_php_native_${DT}.log"
  \cp -a "${CENTMINLOGDIR}/gcc_php_diff_native-vs-x86-64.log" "${CENTMINLOGDIR}/gcc_php_diff_native-vs-x86-64_${DT}.log"
  echo
  grep -E -- '-march=|-mtune|-mavx|-msse4|-mpclmul' ${CENTMINLOGDIR}/gcc_php_diff_native-vs-x86-64.log
  # if non native target x86-64 is used 
  # pick up important native cpu instructions
  # and manually pass them to x86-64 target
  if [[ "$MARCH_TARGETNATIVE" = [yY] ]]; then
    GCC_NONNATIVEFLAGS=""
  else
    GCC_NONNATIVEFLAGS=" $(grep -E 'march=|mtune|mavx|msse4|mpclmul' "${CENTMINLOGDIR}/gcc_php_native.log" | grep -Ev 'march|mtune|avx512' | grep enabled | sed -e 's|\[||g' -e 's|\]||g' -e 's|enabled||g' | xargs)"
    echo
    echo "gcc -c -Q -march=${march_flag}${GCC_NONNATIVEFLAGS}${PHPEXTRA_CFLAGS} --help=target | grep -E 'mtune|mprefer-vector-width|march|msse|msse2|msse2avx|msse3|mavx|msse4|mssse3|mpclmul' | tee ${CENTMINLOGDIR}/gcc_php_x86-64-non-native.log"
    gcc -c -Q -march=${march_flag}${GCC_NONNATIVEFLAGS}${PHPEXTRA_CFLAGS} --help=target | grep -E 'mtune|mprefer-vector-width|march|msse|msse2|msse2avx|msse3|mavx|msse4|mssse3|mpclmul' | tee "${CENTMINLOGDIR}/gcc_php_x86-64-non-native.log"
    \cp -a "${CENTMINLOGDIR}/gcc_php_x86-64-non-native.log" "${CENTMINLOGDIR}/gcc_php_x86-64-non-native_${DT}.log"
  fi
  echo
  echo "GCC_NONNATIVEFLAGS=$GCC_NONNATIVEFLAGS"
    echo

  # for PHP_LTO='y'
  if [[ "$PHP_LTO" = [yY] && "$CPUS_LTO" -ge '8' ]]; then
    PHP_FLTO_CPUS='=2'
    PHP_FLTO_COMP_LEVEL=' -flto-compression-level=1'
    PHP_FLTO_LDFLAGS=""
  fi

  if [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$PHP_GSPLITDWARF" = [nN] && "$PHP_LTO" = [yY] && "$PHP_LDMOLD" = [yY] ]] && [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    # remove  -gsplit-dwarf when PHP_LTO='y' seems *.dwo files aren't cleaned from /tmp with it enabled
    # PHP_GSPLITDWARF=n set when march_hostcheck function matches certain VPS host ASNs
    echo "1 SET_PHPEXTRA_CFLAGS=\" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects${PHP_MOLDOPT} -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}\""
    SET_PHPEXTRA_CFLAGS=" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects${PHP_MOLDOPT} -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}"
    PHPLTOOPT=' --disable-gcc-global-regs'
  elif [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$PHP_GSPLITDWARF" = [nN] && "$PHP_LTO" = [yY] ]]; then
    # remove  -gsplit-dwarf when PHP_LTO='y' seems *.dwo files aren't cleaned from /tmp with it enabled
    # PHP_GSPLITDWARF=n set when march_hostcheck function matches certain VPS host ASNs
    echo "1 SET_PHPEXTRA_CFLAGS=\" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects -fuse-ld=gold -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}\""
    SET_PHPEXTRA_CFLAGS=" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects -fuse-ld=gold -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}"
    PHPLTOOPT=' --disable-gcc-global-regs'
  elif [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$PHP_GSPLITDWARF" = [yY] && "$PHP_LTO" = [yY] && "$PHP_LDMOLD" = [yY] ]] && [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    # remove  -gsplit-dwarf when PHP_LTO='y' seems *.dwo files aren't cleaned from /tmp with it enabled
    echo "1 SET_PHPEXTRA_CFLAGS=\" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects${PHP_MOLDOPT} -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}\""
    SET_PHPEXTRA_CFLAGS=" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects${PHP_MOLDOPT} -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}"
    PHPLTOOPT=' --disable-gcc-global-regs'
  elif [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$PHP_GSPLITDWARF" = [yY] && "$PHP_LTO" = [yY] ]]; then
    # remove  -gsplit-dwarf when PHP_LTO='y' seems *.dwo files aren't cleaned from /tmp with it enabled
    echo "1 SET_PHPEXTRA_CFLAGS=\" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects -fuse-ld=gold -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}\""
    SET_PHPEXTRA_CFLAGS=" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects -fuse-ld=gold -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}"
    PHPLTOOPT=' --disable-gcc-global-regs'
  elif [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$PHP_GSPLITDWARF" = [yY] && "$PHP_LTO" = [nN] ]]; then
    echo "2 SET_PHPEXTRA_CFLAGS=\" -gsplit-dwarf -Wno-deprecated-declarations${PHP_MOLDOPT}${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}\""
    SET_PHPEXTRA_CFLAGS=" -gsplit-dwarf -Wno-deprecated-declarations${PHP_MOLDOPT}${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}"
    PHPLTOOPT=""
  elif [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$PHP_GSPLITDWARF" = [nN] && "$PHP_LTO" = [nN] ]]; then
    echo "3 SET_PHPEXTRA_CFLAGS=\" -Wno-deprecated-declarations${PHP_MOLDOPT}${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}\""
    SET_PHPEXTRA_CFLAGS=" -Wno-deprecated-declarations${PHP_MOLDOPT}${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}"
    PHPLTOOPT=""
  elif [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$PHP_LTO" = [yY] ]]; then
    echo "4 SET_PHPEXTRA_CFLAGS=\" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects -fuse-ld=gold -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}\""
    SET_PHPEXTRA_CFLAGS=" -flto${PHP_FLTO_CPUS}${PHP_FLTO_COMP_LEVEL} -fno-fat-lto-objects -fuse-ld=gold -fuse-linker-plugin -flto-partition=balanced -Wno-deprecated-declarations${DEVTOOLSETPHP_FALLTHROUGH}${DEVTOOLSETPHP_EXTRAFLAGS}${PHPEXTRA_CFLAGS}"
    PHPLTOOPT=' --disable-gcc-global-regs'
  else
    echo "5 SET_PHPEXTRA_CFLAGS="
    echo "PHPLTOOPT="
  fi

  if [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' && "$SSECHECK" = '[enabled]' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    if [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -gt '40805' && "$GCC_FALIGN_FUNCTION" = [yY] ]]; then
      FALIGN_FUNCTION_OPT=' -falign-functions=32'
    else
      FALIGN_FUNCTION_OPT=''
    fi
    if [[ "$MARCH_TARGETNATIVE" = [nN] ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}${GCC_NONNATIVEFLAGS}"
    elif [[ "$CPU_MARCH" = 'silvermont' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=silvermont"
      echo
      echo "gcc -c -Q -march=silvermont${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=silvermont${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'bonnell' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=bonnell"
      echo
      echo "gcc -c -Q -march=bonnell${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=bonnell${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'graniterapids-d' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=graniterapids-d${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=graniterapids-d${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=graniterapids-d${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'graniterapids' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=graniterapids${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=graniterapids${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=graniterapids${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'emeraldrapids' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=emeraldrapids${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=emeraldrapids${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=emeraldrapids${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'grandridge' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=grandridge${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=grandridge${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=grandridge${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'sierraforest' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=sierraforest${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=sierraforest${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=sierraforest${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'meteorlake' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=meteorlake${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=meteorlake${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=meteorlake${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'raptorlake' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=raptorlake${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=raptorlake${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=raptorlake${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'sapphirerapids' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=sapphirerapids${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=sapphirerapids${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=sapphirerapids${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'alderlake' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=alderlake${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=alderlake${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=alderlake${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'rocketlake' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=rocketlake${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=rocketlake${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=rocketlake${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'cascadelake' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=cascadelake${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=cascadelake${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=cascadelake${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'cannonlake' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=cannonlake${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=cannonlake${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=cannonlake${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'skylake-avx512' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=skylake-avx512${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=skylake-avx512${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=skylake-avx512${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'skylake' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=skylake${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=skylake${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=skylake${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'broadwell' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=broadwell${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=broadwell${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=broadwell${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'haswell' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=haswell${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=haswell${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=haswell${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'ivybridge' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=ivybridge${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=ivybridge${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=ivybridge${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'sandybridge' && "$(cat /proc/cpuinfo | grep -o 'avx' | uniq)" = 'avx' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=sandybridge${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=sandybridge${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=sandybridge${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'westmere' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=westmere"
      echo
      echo "gcc -c -Q -march=westmere${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=westmere${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'nehalem' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=nehalem"
      echo
      echo "gcc -c -Q -march=nehalem${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=nehalem${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'core-avx2' && "$(cat /proc/cpuinfo | grep -o 'avx' | uniq)" = 'avx' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=core-avx2${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=core-avx2${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=core-avx2${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'core-avx-i' && "$(cat /proc/cpuinfo | grep -o 'avx' | uniq)" = 'avx' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=core-avx-i${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=core-avx-i${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=core-avx-i${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'corei7-avx' && "$(cat /proc/cpuinfo | grep -o 'avx' | uniq)" = 'avx' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=corei7-avx${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=corei7-avx${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=corei7-avx${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CPU_MARCH" = 'corei7' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=corei7${FALIGN_FUNCTION_OPT}"
      echo
      echo "gcc -c -Q -march=corei7${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=corei7${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CENTOS_SIX" = '6' && "$CPU_MARCH" = 'core2' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=core2"
      echo
      echo "gcc -c -Q -march=core2${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=core2${PHPEXTRA_CFLAGS} --help=target
      echo
    elif [[ "$CENTOS_SEVEN" = '7' && "$CPU_MARCH" = 'core2' ]]; then
      PHP_MTUNEOPT="-m${CCM} -march=core2"
      echo
      echo "gcc -c -Q -march=core2${PHPEXTRA_CFLAGS} --help=target"
      gcc -c -Q -march=core2${PHPEXTRA_CFLAGS} --help=target
      echo
    else
      PHP_MTUNEOPT="-m${CCM} -mtune=native"
    fi
    # if only 1 cpu thread use -O2 to keep compile times sane
    if [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '1' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    elif [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '2' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    else
      echo "export CFLAGS=\"-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    fi
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'AuthenticAMD' && "$CPU_MARCH" = 'znver1' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}"
    # if only 1 cpu thread use -O2 to keep compile times sane
    if [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '1' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    elif [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '2' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    else
      echo "export CFLAGS=\"-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    fi
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'AuthenticAMD' && "$CPU_MARCH" = 'znver2' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}"
    # if only 1 cpu thread use -O2 to keep compile times sane
    if [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '1' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    elif [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '2' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    else
      echo "export CFLAGS=\"-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    fi
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'AuthenticAMD' && "$CPU_MARCH" = 'znver3' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}"
    # if only 1 cpu thread use -O2 to keep compile times sane
    if [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '1' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    elif [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '2' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    else
      echo "export CFLAGS=\"-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    fi
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'AuthenticAMD' && "$CPU_MARCH" = 'znver4' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}"
    # if only 1 cpu thread use -O2 to keep compile times sane
    if [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '1' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    elif [[ "$(grep -c "processor" /proc/cpuinfo)" -eq '2' ]]; then
      echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    else
      echo "export CFLAGS=\"-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
      export CFLAGS="-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    fi
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' && ! -z "$(echo $MARCHCHECK | grep 'core-avx-i')" ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -mtune=native"
    echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
    export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' && ! -z "$(echo $MARCHCHECK | grep 'corei7')" ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -mtune=native"
    echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
    export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' && ! -z "$(echo $MARCHCHECK | grep 'core2')" ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -mtune=native"
    echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
    export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' && ! -z "$(echo $MARCHCHECK | grep 'pentium')" ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -mtune=native"
    echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
    export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' && "$SSECHECK" = '[disabled]' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -mtune=native"
    echo "export CFLAGS=\"-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
    export CFLAGS="-O3 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' && -z "$SSECHECK" ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -mtune=generic"
    echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
    export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" != 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    CCM=32
    PHP_MTUNEOPT="-m${CCM} -mtune=generic"
    echo "export CFLAGS=\"-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}\""
    export CFLAGS="-O2 $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    echo "export CXXFLAGS=\"$CFLAGS\""
    export CXXFLAGS="$CFLAGS"
  elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'AuthenticAMD' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    # AMD models without a znver rule above (Zen 5 and newer, bdver*) get the
    # same -march as znver1-4 and nginx instead of the generic -O2 fallback.
    # Explicit CFLAGS/CXXFLAGS are kept, as in that fallback.
    CCM=64
    PHP_MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}"
    PHP_AMD_OPTLEVEL='-O3'
    # if only 1 or 2 cpu threads use -O2 to keep compile times sane
    if [[ "$(grep -c "processor" /proc/cpuinfo)" -le '2' ]]; then
      PHP_AMD_OPTLEVEL='-O2'
    fi
    PHP_AMD_FLAGS="${PHP_AMD_OPTLEVEL} $PHP_MTUNEOPT -pipe${SET_PHPEXTRA_CFLAGS}"
    # each default comes from the generated flags, so a C-only option in an
    # explicit CFLAGS (e.g. -std=gnu17) never reaches CXXFLAGS
    export CFLAGS="${CFLAGS:-$PHP_AMD_FLAGS}"
    export CXXFLAGS="${CXXFLAGS:-$PHP_AMD_FLAGS}"
    echo "export CFLAGS=\"$CFLAGS\""
    echo "export CXXFLAGS=\"$CXXFLAGS\""
  else
    PHP_MTUNEOPT=""
    if [[ "$CLANG_PHP" != [yY] ]]; then
      # Keep optimization when the CPU model has no tuning rule.
      export CFLAGS="${CFLAGS:--O2 -pipe${SET_PHPEXTRA_CFLAGS}}"
    fi
  fi
fi

# zend opcache hugepages
# PHP slot builds leave the host huge page settings to the primary PHP
if [[ -z "${CMM_PHP_SLOT:-}" && "$PHPMUVER" > 7 && ! -f /proc/user_beancounters ]]; then
  opcachehugepages || return $?
else
  if [ -f "${CONFIGSCANDIR}/zendopcache.ini" ]; then
    if [[ "$(grep 'opcache.huge_code_pages' ${CONFIGSCANDIR}/zendopcache.ini)" ]]; then
      sed -i 's|^opcache.huge_code_pages=1|;opcache.huge_code_pages=0|' ${CONFIGSCANDIR}/zendopcache.ini
      sed -i 's|^;opcache.huge_code_pages=1|;opcache.huge_code_pages=0|' ${CONFIGSCANDIR}/zendopcache.ini
      sed -i 's|^opcache.huge_code_pages=0|;opcache.huge_code_pages=0|' ${CONFIGSCANDIR}/zendopcache.ini
      sed -i 's|^;opcache.huge_code_pages=0|;opcache.huge_code_pages=0|' ${CONFIGSCANDIR}/zendopcache.ini     
    fi    
  fi  
fi

# install check & set PHP_OPENSSLOPT
  echo "PHP_OPENSSLOPT install check"
  echo "$PHPMVER"
  echo "$PHPVER_ID"
  if [[ "$PHP_CUSTOMSSL" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMVER" = '8.4' ]]; then
    if [[ "$LIBRESSL_SWITCH" = [yY] ]]; then
      PHP_OPENSSLOPT='--with-openssl=/opt/libressl'
      ln -sfn /opt/libressl/lib /opt/libressl/lib64
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMVER" = '8.4' ]] && [[ "$DETECTOPENSSL_THREEZERO" = '3.0' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      PHP_OPENSSLOPT="--with-openssl=${OPENSSL_CUSTOMPATH}"
      ln -sfn "${OPENSSL_CUSTOMPATH}/lib64" "${OPENSSL_CUSTOMPATH}/lib"
      echo "PHP_CUSTOMSSL=Y: install PHP + OpenSSL 3.1 OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
      export PKG_CONFIG_PATH=${OPENSSL_CUSTOMPATH}/lib/pkgconfig
      if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
          \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
      fi
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMVER" = '8.4' ]] && [[ "$DETECTOPENSSL_THREEONE" = '3.1' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      PHP_OPENSSLOPT="--with-openssl=${OPENSSL_CUSTOMPATH}"
      ln -sfn "${OPENSSL_CUSTOMPATH}/lib64" "${OPENSSL_CUSTOMPATH}/lib"
      echo "PHP_CUSTOMSSL=Y: install PHP + OpenSSL 3.1 OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
      export PKG_CONFIG_PATH=${OPENSSL_CUSTOMPATH}/lib/pkgconfig
      if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
          \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
      fi
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMVER" = '8.4' ]] && [[ "$DETECTOPENSSL_THREETWO" = '3.2' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      PHP_OPENSSLOPT="--with-openssl=${OPENSSL_CUSTOMPATH}"
      ln -sfn "${OPENSSL_CUSTOMPATH}/lib64" "${OPENSSL_CUSTOMPATH}/lib"
      echo "PHP_CUSTOMSSL=Y: install PHP + OpenSSL 3.1 OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
      export PKG_CONFIG_PATH=${OPENSSL_CUSTOMPATH}/lib/pkgconfig
      if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
          \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
      fi
    elif [[ -d /opt/el-compat-quic && "$EL_COMPAT_QUIC_OPENSSL_INSTALL" = [yY] && "$DETECTOPENSSL_THREEZERO" != '3.0' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH='/opt/el-compat-quic'
      PHP_OPENSSLOPT="--with-openssl=${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}"
      PHP_OPENSSL_CURL_OPT="=${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}"
      PHP_OPENSSL_IMAP_OPT="=${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}"
      ln -sfn "${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}/lib" "${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}/lib64"
      echo "install PHP OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
    elif [[ -d /opt/el-compat && "$EL_COMPAT_OPENSSL_INSTALL" = [yY] && "$DETECTOPENSSL_THREEZERO" != '3.0' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      EL_COMPAT_OPENSSL_CUSTOMPATH='/opt/el-compat'
      PHP_OPENSSLOPT="--with-openssl=${EL_COMPAT_OPENSSL_CUSTOMPATH}"
      PHP_OPENSSL_CURL_OPT="=${EL_COMPAT_OPENSSL_CUSTOMPATH}"
      PHP_OPENSSL_IMAP_OPT="=${EL_COMPAT_OPENSSL_CUSTOMPATH}"
      ln -sfn "${EL_COMPAT_OPENSSL_CUSTOMPATH}/lib" "${EL_COMPAT_OPENSSL_CUSTOMPATH}/lib64"
      echo "install PHP OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${EL_COMPAT_OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${EL_COMPAT_OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
    elif [[ "$DETECTOPENSSL_THREEZERO" != '3.0' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      PHP_OPENSSLOPT="--with-openssl=${OPENSSL_CUSTOMPATH}"
      ln -sfn "${OPENSSL_CUSTOMPATH}/lib64" "${OPENSSL_CUSTOMPATH}/lib"
      echo "install PHP OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
      export PKG_CONFIG_PATH=${OPENSSL_CUSTOMPATH}/lib/pkgconfig
      if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
          \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
      fi
    else
      PHP_OPENSSLOPT='--with-openssl'
    fi
  else
    PHP_OPENSSLOPT='--with-openssl'
  fi

  # # ------------------------------------------------------------------
  # #  EL9  +  PHP 7.4/8.0  →  link against compat-openssl11 shipped libs
  # # ------------------------------------------------------------------
  # if [[ "$CENTOS_NINE" -eq 9 ]] && [[ "$PHPMVER" =~ ^(7\.4|8\.0)$ ]]; then
  #     if rpm -q compat-openssl11-devel &>/dev/null; then
  #         # headers /usr/include/openssl ; libs /lib64/openssl11
  #         PHP_OPENSSLOPT='--with-openssl=/usr'
  #         export PKG_CONFIG_PATH="/usr/lib64/openssl11/pkgconfig:${PKG_CONFIG_PATH}"
  #     fi
  # fi

  echo "PHP_OPENSSLOPT upgrade check"
  echo "$PHPMUVER"
  echo "$PHPVER_ID"
# upgrades check & set PHP_OPENSSLOPT
  if [[ "$PHP_CUSTOMSSL" = [yY] ]] && [[ "$PHPMUVER" = '7.4' || "$PHPMUVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
    if [[ "$LIBRESSL_SWITCH" = [yY] ]]; then
      PHP_OPENSSLOPT='--with-openssl=/opt/libressl'
      ln -sfn /opt/libressl/lib /opt/libressl/lib64
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMUVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPMUVER" = '8.6' ]] && [[ "$DETECTOPENSSL_THREEZERO" = '3.0' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      PHP_OPENSSLOPT="--with-openssl=${OPENSSL_CUSTOMPATH}"
      ln -sfn "${OPENSSL_CUSTOMPATH}/lib64" "${OPENSSL_CUSTOMPATH}/lib"
      echo "PHP_CUSTOMSSL=Y: upgrade PHP + OpenSSL 3.1 OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
      export PKG_CONFIG_PATH=${OPENSSL_CUSTOMPATH}/lib/pkgconfig
      if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
          \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
      fi
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMUVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPMUVER" = '8.6' ]] && [[ "$DETECTOPENSSL_THREEONE" = '3.1' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      PHP_OPENSSLOPT="--with-openssl=${OPENSSL_CUSTOMPATH}"
      ln -sfn "${OPENSSL_CUSTOMPATH}/lib64" "${OPENSSL_CUSTOMPATH}/lib"
      echo "PHP_CUSTOMSSL=Y: upgrade PHP + OpenSSL 3.1 OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
      export PKG_CONFIG_PATH=${OPENSSL_CUSTOMPATH}/lib/pkgconfig
      if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
          \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
      fi
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMUVER" = '8.1' || "$PHPMUVER" = '8.2' || "$PHPMUVER" = '8.3' || "$PHPMUVER" = '8.4' || "$PHPMUVER" = '8.5' || "$PHPMUVER" = '8.6' ]] && [[ "$DETECTOPENSSL_THREETWO" = '3.2' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      PHP_OPENSSLOPT="--with-openssl=${OPENSSL_CUSTOMPATH}"
      ln -sfn "${OPENSSL_CUSTOMPATH}/lib64" "${OPENSSL_CUSTOMPATH}/lib"
      echo "PHP_CUSTOMSSL=Y: upgrade PHP + OpenSSL 3.1 OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
      export PKG_CONFIG_PATH=${OPENSSL_CUSTOMPATH}/lib/pkgconfig
      if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
          \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
      fi
    elif [[ -d /opt/el-compat-quic && "$EL_COMPAT_QUIC_OPENSSL_INSTALL" = [yY] && "$DETECTOPENSSL_THREEZERO" != '3.0' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH='/opt/el-compat-quic'
      PHP_OPENSSLOPT="--with-openssl=${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}"
      PHP_OPENSSL_CURL_OPT="=${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}"
      PHP_OPENSSL_IMAP_OPT="=${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}"
      ln -sfn "${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}/lib" "${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}/lib64"
      echo "upgrade PHP OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${EL_COMPAT_QUIC_OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
    elif [[ -d /opt/el-compat && "$EL_COMPAT_OPENSSL_INSTALL" = [yY] && "$DETECTOPENSSL_THREEZERO" != '3.0' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      EL_COMPAT_OPENSSL_CUSTOMPATH='/opt/el-compat'
      PHP_OPENSSLOPT="--with-openssl=${EL_COMPAT_OPENSSL_CUSTOMPATH}"
      PHP_OPENSSL_CURL_OPT="=${EL_COMPAT_OPENSSL_CUSTOMPATH}"
      PHP_OPENSSL_IMAP_OPT="=${EL_COMPAT_OPENSSL_CUSTOMPATH}"
      ln -sfn "${EL_COMPAT_OPENSSL_CUSTOMPATH}/lib" "${EL_COMPAT_OPENSSL_CUSTOMPATH}/lib64"
      echo "upgrade PHP OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${EL_COMPAT_OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${EL_COMPAT_OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
    elif [[ "$DETECTOPENSSL_THREEZERO" != '3.0' && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
      PHP_OPENSSLOPT="--with-openssl=${OPENSSL_CUSTOMPATH}"
      ln -sfn "${OPENSSL_CUSTOMPATH}/lib64" "${OPENSSL_CUSTOMPATH}/lib"
      echo "upgrade PHP OPENSSL_CFLAGS + OPENSSL_LIBS"
      export OPENSSL_CFLAGS="-I${OPENSSL_CUSTOMPATH}/include"
      export OPENSSL_LIBS="-L${OPENSSL_CUSTOMPATH}/lib -lssl -lcrypto -ldl -lpthread"
      export PKG_CONFIG_PATH=${OPENSSL_CUSTOMPATH}/lib/pkgconfig
      if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
          \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
      fi
    else
      PHP_OPENSSLOPT='--with-openssl'
    fi
  else
    PHP_OPENSSLOPT='--with-openssl'
  fi

  # # ------------------------------------------------------------------
  # #  EL9  +  PHP 7.4/8.0  →  link against compat-openssl11 shipped libs
  # # ------------------------------------------------------------------
  # if [[ "$CENTOS_NINE" -eq 9 ]] && [[ "$PHPMUVER" =~ ^(7\.4|8\.0)$ ]]; then
  #     if rpm -q compat-openssl11-devel &>/dev/null; then
  #         # headers /usr/include/openssl ; libs /lib64/openssl11
  #         PHP_OPENSSLOPT='--with-openssl=/usr'
  #         export PKG_CONFIG_PATH="/usr/lib64/openssl11/pkgconfig:${PKG_CONFIG_PATH}"
  #     fi
  # fi


# uw-imap-devel for --with-imap; a PHP slot build pins it to the installed libc-client (inc/imap.inc)
phpimap_devel_install

# Configure IMAP extension options
# Use custom compiled path if available (CentOS 7 + custom OpenSSL)
if [[ -n "$PHP_IMAP_CUSTOM_PATH" && "$PHPIMAP" = [yY] ]]; then
  IMAPOPT=" --with-imap=$PHP_IMAP_CUSTOM_PATH --with-imap-ssl${PHP_OPENSSL_IMAP_OPT}"
  echo "Using custom compiled uw-imap from: $PHP_IMAP_CUSTOM_PATH"
elif [[ "$PHPIMAP" = [yY] ]]; then
  IMAPOPT=" --with-imap --with-imap-ssl${PHP_OPENSSL_IMAP_OPT}"
else
  IMAPOPT=""
fi

if [[ "$PHPMVER" = '5.5' || "$PHPMVER" = '5.6' || "$PHPMVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMVER" = '7.3' ]]; then
  PHP_OPENSSLOPT='--with-openssl'
fi
if [[ "$PHPMUVER" = '5.5' || "$PHPMUVER" = '5.6' || "$PHPMUVER" = '7.0' || "$PHPMUVER" = '7.1' || "$PHPMUVER" = '7.2' || "$PHPMUVER" = '7.3' ]]; then
  PHP_OPENSSLOPT='--with-openssl'
fi

if [[ "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  # seems PHP 7.3 must use libzip unlike PHP 7.2 which can compile without it
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
    PHP_LIBZIP='n'
    if ! rpm -qa | grep -qw remi-libzip-devel; then
      # -devel requires its exact remi-libzip build; naming remi-libzip too lets a
      # newer remi-safe build conflict with a lagging remi mirror's -devel
      yum -y install remi-libzip-devel --enablerepo=remi
    fi
    export LIBZIP_CFLAGS='-I/opt/remi/libzip/include'
    export LIBZIP_LIBS="-L/opt/remi/libzip/lib64 -lzip"
    echo "remi libzip"
    LIBZIP_OPT=' --with-libzip=/opt/remi/libzip/lib64'
    LIBZIP_LD_PATH="/opt/remi/libzip/lib64:"
    LIBZIP_RPATH=' -Wl,-rpath,/opt/remi/libzip/lib64'
    LIBZIP_PKG_CONFIG_PATH="/opt/remi/libzip/lib64/pkgconfig:"
    if [[ -z "${CMM_PHP_SLOT:-}" && -f /etc/ld.so.conf.d/libzip.conf ]]; then
      rm -f /etc/ld.so.conf.d/libzip.conf
      ldconfig
    fi
  elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" = [yY] ]]; then
    php_imagemagick_seven_detected_libzip
  elif [[ "$CENTOS_SEVEN" -eq '7' ]]; then
    LIBZIP_RPATH=' -Wl,-rpath,/usr/lib64'
    LIBZIP_PKG_CONFIG_PATH="/usr/lib64/pkgconfig:"
    # Fix: When PHP_CUSTOMSSL_FORCE='y', prepend custom OpenSSL rpath
    # to ensure runtime linker searches /opt/openssl/lib BEFORE /usr/lib64
    if [[ "$PHP_CUSTOMSSL_FORCE" = [yY] && "$PHP_CUSTOMSSL" = [yY] ]]; then
      LIBZIP_RPATH=" -Wl,-rpath,${OPENSSL_CUSTOMPATH}/lib -Wl,-rpath,/usr/lib64"
      echo "Custom OpenSSL rpath added for CentOS 7: ${OPENSSL_CUSTOMPATH}/lib"
    fi
  fi
fi
########################################################################
# RPM Installation Helper Functions for PHP Dependencies (EL10)
# Provides fast RPM-based installation with automatic fallback to source
########################################################################

install_libsodium_rpm() {
  local el_version="$1"
  local rpm_url="${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/libsodium/libsodium-custom-${LIBSODIUM_VER}-1.el${el_version}.x86_64.rpm"
  local rpm_file="${DIR_TMP}/libsodium-custom-${LIBSODIUM_VER}-1.el${el_version}.x86_64.rpm"

  echo "----------------------------------------------------------------------"
  echo "Attempting to install libsodium ${LIBSODIUM_VER} from RPM..."
  echo "URL: $rpm_url"
  echo "----------------------------------------------------------------------"

  # Download RPM
  wget${ipv_forceopt_wget} "$rpm_url" -O "$rpm_file" --tries=3

  if [[ -f "$rpm_file" && -s "$rpm_file" ]]; then
    echo "RPM downloaded successfully, installing..."
    time $YUMDNFBIN -y install "$rpm_file"

    # Verify installation
    if rpm -q libsodium-custom >/dev/null 2>&1; then
      echo "----------------------------------------------------------------------"
      echo "libsodium-custom RPM installed successfully"
      echo "Installation method: RPM (saved ~15-30 seconds vs source compilation)"
      echo "----------------------------------------------------------------------"
      rpm -qi libsodium-custom
      echo "----------------------------------------------------------------------"
      return 0
    else
      echo "RPM installation failed verification"
      return 1
    fi
  else
    echo "RPM download failed or file is empty"
    return 1
  fi
}

# EL10 EPEL ships a current libsodium-devel: use it when it is at least
# LIBSODIUM_VER, so no custom RPM upload or source build is needed
install_libsodium_epel() {
  local epel_ver=""
  if rpm -q libsodium-devel >/dev/null 2>&1; then
    epel_ver=$(rpm -q --qf '%{VERSION}' libsodium-devel)
  else
    epel_ver=$(dnf -q repoquery --latest-limit 1 --qf '%{version}' libsodium-devel --enablerepo=epel 2>/dev/null | tail -n1)
  fi
  if [[ -z "$epel_ver" || "$(printf '%s\n' "$LIBSODIUM_VER" "$epel_ver" | sort -V | head -n1)" != "$LIBSODIUM_VER" ]]; then
    echo "EPEL libsodium-devel ${epel_ver:-not available} is older than ${LIBSODIUM_VER}"
    return 1
  fi
  echo "----------------------------------------------------------------------"
  echo "Using EPEL libsodium-devel ${epel_ver} (>= ${LIBSODIUM_VER})"
  echo "----------------------------------------------------------------------"
  if ! rpm -q libsodium-devel >/dev/null 2>&1; then
    time dnf -y install libsodium-devel --enablerepo=epel
  fi
  rpm -q libsodium-devel >/dev/null 2>&1 && pkg-config --exists libsodium
}

install_libargon2_rpm() {
  local el_version="$1"
  local rpm_url="${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/libargon2/libargon2-custom-${LIBARGON_VER}-1.el${el_version}.x86_64.rpm"
  local rpm_file="${DIR_TMP}/libargon2-custom-${LIBARGON_VER}-1.el${el_version}.x86_64.rpm"

  echo "----------------------------------------------------------------------"
  echo "Attempting to install libargon2 ${LIBARGON_VER} from RPM..."
  echo "URL: $rpm_url"
  echo "----------------------------------------------------------------------"

  # Download RPM
  wget${ipv_forceopt_wget} "$rpm_url" -O "$rpm_file" --tries=3

  if [[ -f "$rpm_file" && -s "$rpm_file" ]]; then
    echo "RPM downloaded successfully, installing..."
    time $YUMDNFBIN -y install "$rpm_file"

    # Verify installation
    if rpm -q libargon2-custom >/dev/null 2>&1; then
      echo "----------------------------------------------------------------------"
      echo "libargon2-custom RPM installed successfully"
      echo "Installation method: RPM (saved ~10-20 seconds vs source compilation)"
      echo "----------------------------------------------------------------------"
      rpm -qi libargon2-custom
      echo "----------------------------------------------------------------------"
      return 0
    else
      echo "RPM installation failed verification"
      return 1
    fi
  else
    echo "RPM download failed or file is empty"
    return 1
  fi
}

install_libzip_rpm() {
  local el_version="$1"
  local rpm_url="${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/libzip/libzip-custom-${LIBZIP_VER}-1.el${el_version}.x86_64.rpm"
  local rpm_file="${DIR_TMP}/libzip-custom-${LIBZIP_VER}-1.el${el_version}.x86_64.rpm"

  echo "----------------------------------------------------------------------"
  echo "Attempting to install libzip ${LIBZIP_VER} from RPM..."
  echo "URL: $rpm_url"
  echo "----------------------------------------------------------------------"

  # Download RPM
  wget${ipv_forceopt_wget} "$rpm_url" -O "$rpm_file" --tries=3

  if [[ -f "$rpm_file" && -s "$rpm_file" ]]; then
    echo "RPM downloaded successfully, installing..."
    time $YUMDNFBIN -y install "$rpm_file"

    # Verify installation
    if rpm -q libzip-custom >/dev/null 2>&1; then
      echo "----------------------------------------------------------------------"
      echo "libzip-custom RPM installed successfully"
      echo "Installation method: RPM (saved ~18-28 seconds vs source compilation)"
      echo "----------------------------------------------------------------------"
      rpm -qi libzip-custom
      echo "----------------------------------------------------------------------"
      return 0
    else
      echo "RPM installation failed verification"
      return 1
    fi
  else
    echo "RPM download failed or file is empty"
    return 1
  fi
}

########################################################################

if [[ "$PHP_ARGON" = [yY] ]]; then
  # alias for PHP 7.2 argon support
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
    PHP_LIBZIP='n'
    PHP_ARGON='y'
  elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" = [yY] ]]; then
    php_imagemagick_seven_detected_libzip
  else
    PHP_LIBZIP='y'
  fi
elif [[ "$PHP_ARGON" = [nN] && "$PHP_LIBZIP" = [nN] ]]; then
  # alias for PHP 7.2 argon support
  PHP_LIBZIP='n'
fi
if [[ "$PHP_LIBZIP" = [yY] || "$PHP_ARGON" = [yY] ]] && [[ "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  ARGONTWO_OPT=' --with-password-argon2'
  LIBSODIUM_OPT=' --with-sodium'
  echo "libzip check PHPMVER = $PHPMVER"
  echo "libzip check PHPMUVER = $PHPMUVER"
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    LIBDIR_LIBZIP='lib64'
  else
    LIBDIR_LIBZIP='lib'
  fi
  if [[ "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
    # https://bugs.php.net/bug.php?id=76483
    # PHP 7.4 not finding libzip paths
    if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
      export LIBZIP_CFLAGS='-I/opt/remi/libzip/include'
      export LIBZIP_LIBS="-L/opt/remi/libzip/lib64 -lzip"
      echo "remi libzip"
      LIBZIP_OPT=' --with-libzip=/opt/remi/libzip/lib64'
      LIBZIP_LD_PATH="/opt/remi/libzip/lib64:"
      LIBZIP_RPATH=' -Wl,-rpath,/opt/remi/libzip/lib64'
      LIBZIP_PKG_CONFIG_PATH="/opt/remi/libzip/lib64/pkgconfig:"
      if [[ -z "${CMM_PHP_SLOT:-}" && -f /etc/ld.so.conf.d/libzip.conf ]]; then
        rm -f /etc/ld.so.conf.d/libzip.conf
        ldconfig
      fi
      libzip_remove
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" = [yY] ]]; then
      php_imagemagick_seven_detected_libzip
      echo "php 8.x libzip"
    else
      export LIBZIP_CFLAGS='-I/usr/local/include'
      export LIBZIP_LIBS="-L/usr/local/${LIBDIR_LIBZIP} -lzip"
      echo "php 8.x libzip"
      LIBZIP_OPT=' --with-libzip'
    fi
  elif [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' ]]; then
    # https://bugs.php.net/bug.php?id=76483
    # PHP 7.4 not finding libzip paths
    if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
      export LIBZIP_CFLAGS='-I/opt/remi/libzip/include'
      export LIBZIP_LIBS="-L/opt/remi/libzip/lib64 -lzip"
      echo "remi libzip"
      LIBZIP_OPT=' --with-libzip=/opt/remi/libzip/lib64'
      LIBZIP_LD_PATH="/opt/remi/libzip/lib64:"
      LIBZIP_RPATH=' -Wl,-rpath,/opt/remi/libzip/lib64'
      LIBZIP_PKG_CONFIG_PATH="/opt/remi/libzip/lib64/pkgconfig:"
      if [[ -z "${CMM_PHP_SLOT:-}" && -f /etc/ld.so.conf.d/libzip.conf ]]; then
        rm -f /etc/ld.so.conf.d/libzip.conf
        ldconfig
      fi
      libzip_remove
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" = [yY] ]]; then
      php_imagemagick_seven_detected_libzip
      echo "php 7.4 libzip"
    else
      export LIBZIP_CFLAGS='-I/usr/local/include'
      export LIBZIP_LIBS="-L/usr/local/${LIBDIR_LIBZIP} -lzip"
      echo "php 7.4 libzip"
      LIBZIP_OPT=' --with-libzip'
    fi
  else
    # PHP 7.4 not finding libzip paths
    if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
      export LIBZIP_CFLAGS='-I/opt/remi/libzip/include'
      export LIBZIP_LIBS="-L/opt/remi/libzip/lib64 -lzip"
      echo "remi libzip"
      LIBZIP_OPT=' --with-libzip=/opt/remi/libzip/lib64'
      LIBZIP_LD_PATH="/opt/remi/libzip/lib64:"
      LIBZIP_RPATH=' -Wl,-rpath,/opt/remi/libzip/lib64'
      LIBZIP_PKG_CONFIG_PATH="/opt/remi/libzip/lib64/pkgconfig:"
      if [[ -z "${CMM_PHP_SLOT:-}" && -f /etc/ld.so.conf.d/libzip.conf ]]; then
        rm -f /etc/ld.so.conf.d/libzip.conf
        ldconfig
      fi
      libzip_remove
    elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" = [yY] ]]; then
      php_imagemagick_seven_detected_libzip
      echo "non php 7.4 libzip"
    else
      export LIBZIP_CFLAGS='-I/usr/local/include'
      export LIBZIP_LIBS="-L/usr/local/${LIBDIR_LIBZIP} -lzip"
      echo "non php 7.4 libzip"
      LIBZIP_OPT=' --with-libzip'
    fi
  fi
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" = [yY] ]]; then
    php_imagemagick_seven_detected_libzip
  elif [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ ! -f /usr/local/include/zip.h || ! -d "${DIR_TMP}/libzip-${LIBZIP_VER}" || "$LIBZIP_CUSTOMSSL_REBUILD" = 'y' ]]; then
    # Force rebuild if LIBZIP_CUSTOMSSL_REBUILD flag is set (OpenSSL version mismatch detected)
    if [[ "$LIBZIP_CUSTOMSSL_REBUILD" = 'y' ]]; then
      echo "----------------------------------------------------------------------"
      echo "Forcing libzip rebuild due to OpenSSL version mismatch"
      echo "Removing old libzip files..."
      echo "----------------------------------------------------------------------"
      rm -f /usr/local/lib64/libzip.so* /usr/local/lib/libzip.so* /usr/local/include/zip*.h 2>/dev/null || true
      # Clean up source directory to force fresh compilation
      rm -rf "${DIR_TMP}/libzip-${LIBZIP_VER}" 2>/dev/null || true
    fi
    libzip_install
  elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ -f /usr/local/include/zip.h || -f "$(rpm -ql libzip | grep -m1 '.so')" ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
    libzip_remove
  fi
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    LIBDIR_ARGONSODIUM='lib64'
  else
    LIBDIR_ARGONSODIUM='lib'
  fi

  # EL10: system libsodium from EPEL first. Servers that already have a
  # /usr/local libsodium (custom RPM or source build) keep using it.
  LIBSODIUM_SYSTEM='n'
  if [[ "$CENTOS_TEN" -eq '10' ]] && [[ ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libsodium.so" ]]; then
    if install_libsodium_epel; then
      LIBSODIUM_SYSTEM='y'
      LIBSODIUM_OPT=' --with-sodium'
      unset LIBSODIUM_CFLAGS LIBSODIUM_LIBS
    else
      echo "falling back to custom libsodium RPM / source build"
    fi
  fi

  # Try RPM installation first for EL10 (if enabled)
  if [[ "$PHP_USE_CUSTOM_RPMS" = [yY] && "$CENTOS_TEN" -eq '10' && "$LIBSODIUM_SYSTEM" != 'y' ]] && [[ ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libsodium.so" ]]; then
    if ! rpm -q libsodium-custom >/dev/null 2>&1; then
      echo "----------------------------------------------------------------------"
      echo "PHP_USE_CUSTOM_RPMS enabled for EL10 - attempting RPM installation"
      echo "----------------------------------------------------------------------"
      if install_libsodium_rpm "10"; then
        echo "libsodium installed via RPM successfully"
        LIBSODIUM_OPT=' --with-sodium=/usr/local'
        if [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
          export LIBSODIUM_CFLAGS='-I/usr/local/include'
          export LIBSODIUM_LIBS="-L/usr/local/${LIBDIR_ARGONSODIUM} -lsodium"
        fi
      else
        echo "----------------------------------------------------------------------"
        echo "RPM installation failed - falling back to source compilation"
        echo "----------------------------------------------------------------------"
      fi
    else
      echo "----------------------------------------------------------------------"
      echo "libsodium-custom RPM already installed, skipping"
      echo "----------------------------------------------------------------------"
      rpm -qi libsodium-custom
    fi
  fi

  # Source compilation (original logic preserved as fallback)
  if [[ "$PHP_LIBZIP" = [yY] || "$PHP_ARGON" = [yY] ]] && [[ "$LIBSODIUM_SYSTEM" != 'y' ]] && [[ ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libsodium.so" || ( -z "${CMM_PHP_SLOT:-}" && ! -f "${DIR_TMP}/libsodium-${LIBSODIUM_VER}.tar.gz" ) ]]; then
    pushd "$DIR_TMP"
    if [ -s "libsodium-${LIBSODIUM_VER}.tar.gz" ]; then
        cecho "libsodium-${LIBSODIUM_VER}.tar.gz found, skipping download..." $boldgreen
    else
        if [[ "$LIBSODIUM_VER" = '1.0.17' ]]; then
          echo "wget "https://github.com/jedisct1/libsodium/releases/download/${LIBSODIUM_VER}/libsodium-${LIBSODIUM_VER}.tar.gz" --tries=3"
          wget "https://github.com/jedisct1/libsodium/releases/download/${LIBSODIUM_VER}/libsodium-${LIBSODIUM_VER}.tar.gz" --tries=3
        else
          echo "wget "https://github.com/jedisct1/libsodium/releases/download/${LIBSODIUM_VER}-RELEASE/libsodium-${LIBSODIUM_VER}.tar.gz" --tries=3"
          wget "https://github.com/jedisct1/libsodium/releases/download/${LIBSODIUM_VER}-RELEASE/libsodium-${LIBSODIUM_VER}.tar.gz" --tries=3
        fi
        # echo "wget "https://pecl.php.net/get/libsodium-${LIBSODIUM_VER}.tgz" --tries=3"
        # wget "https://pecl.php.net/get/libsodium-${LIBSODIUM_VER}.tgz" --tries=3
        ERROR=$?
        if [[ "$ERROR" != '0' ]]; then
            cecho "Error: libsodium-${LIBSODIUM_VER}.tar.gz download failed." $boldgreen
        else 
            cecho "Download done." $boldyellow
        fi
    fi
    tar xzf libsodium-${LIBSODIUM_VER}.tar.gz
    cd libsodium-${LIBSODIUM_VER}
    make clean
    if [[ "$LIBSODIUM_NATIVE" = [nN] ]]; then
      ./configure --prefix=/usr/local --libdir=/usr/local/${LIBDIR_ARGONSODIUM}
    elif [[ "$LIBSODIUM_NATIVE" = [yY] ]]; then
      ./configure --prefix=/usr/local --enable-opt --libdir=/usr/local/${LIBDIR_ARGONSODIUM}
    fi
    make${MAKETHREADS}
    make install
    LIBSODIUM_OPT=' --with-sodium=/usr/local'
    if [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
      # PHP 7.4 not finding sodium paths
      export LIBSODIUM_CFLAGS='-I/usr/local/include'
      export LIBSODIUM_LIBS="-L/usr/local/${LIBDIR_ARGONSODIUM} -lsodium"
    fi
    # clean up older libsodium versions if they are detected (primary builds only)
    if [[ -z "${CMM_PHP_SLOT:-}" && "$(uname -m)" = 'x86_64' ]] && [[ -f /usr/local/lib/libsodium.so || -f /usr/local/lib/libsodium.so.23 || -f /usr/local/lib/libsodium.so.23.0.0 ]]; then
      rm -f /usr/local/lib/libsodium.so.23
      rm -f /usr/local/lib/libsodium.so
      rm -f /usr/local/lib/libsodium.so.23.0.0
    fi
    popd
  fi
  if [[ "$PHP_LIBZIP" = [yY] || "$PHP_ARGON" = [yY] ]] && [[ -f "/usr/local/${LIBDIR_ARGONSODIUM}/libsodium.so" ]]; then
    # same configure option as a fresh source build when the build above is skipped
    LIBSODIUM_OPT=' --with-sodium=/usr/local'
    export LIBSODIUM_CFLAGS='-I/usr/local/include'
    export LIBSODIUM_LIBS="-L/usr/local/${LIBDIR_ARGONSODIUM} -lsodium"
  fi

  # Try RPM installation first for EL10 (if enabled)
  if [[ "$PHP_USE_CUSTOM_RPMS" = [yY] && "$CENTOS_TEN" -eq '10' ]] && [[ ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libargon2.so" ]]; then
    if ! rpm -q libargon2-custom >/dev/null 2>&1; then
      echo "----------------------------------------------------------------------"
      echo "PHP_USE_CUSTOM_RPMS enabled for EL10 - attempting RPM installation"
      echo "----------------------------------------------------------------------"
      if install_libargon2_rpm "10"; then
        echo "libargon2 installed via RPM successfully"
        ARGONTWO_OPT=' --with-password-argon2'
        if [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
          export ARGON2_CFLAGS='-I/usr/local/include'
          export ARGON2_LIBS="-L/usr/local/${LIBDIR_ARGONSODIUM} -largon2"
        fi
      else
        echo "----------------------------------------------------------------------"
        echo "RPM installation failed - falling back to source compilation"
        echo "----------------------------------------------------------------------"
      fi
    else
      echo "----------------------------------------------------------------------"
      echo "libargon2-custom RPM already installed, skipping"
      echo "----------------------------------------------------------------------"
      rpm -qi libargon2-custom
    fi
  fi

  # Source compilation (original logic preserved as fallback)
  if [[ "$PHP_LIBZIP" = [yY] || "$PHP_ARGON" = [yY] ]] && [[ ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libargon2.so" || ( -z "${CMM_PHP_SLOT:-}" && ! -f "${DIR_TMP}/${LIBARGON_VER}.tar.gz" ) ]]; then
    pushd "$DIR_TMP"
    if [ -s "${LIBARGON_VER}.tar.gz" ]; then
        cecho "${LIBARGON_VER}.tar.gz found, skipping download..." $boldgreen
    else
        echo "wget "https://github.com/P-H-C/phc-winner-argon2/archive/refs/tags/${LIBARGON_VER}.tar.gz" --tries=3"
        wget "https://github.com/P-H-C/phc-winner-argon2/archive/refs/tags/${LIBARGON_VER}.tar.gz" --tries=3
        ERROR=$?
        if [[ "$ERROR" != '0' ]]; then
            cecho "Error: ${LIBARGON_VER}.tar.gz download failed." $boldgreen
        else 
            cecho "Download done." $boldyellow
        fi
    fi
    # rm -rf phc-winner-argon2-${LIBARGON_VER}
    rm -rf "/usr/local/${LIBDIR_ARGONSODIUM}/libargon2.so"
    tar xzf ${LIBARGON_VER}.tar.gz
    cd phc-winner-argon2-${LIBARGON_VER}
    make clean
    make${MAKETHREADS}
    make install PREFIX=/usr/local LIBRARY_REL=${LIBDIR_ARGONSODIUM}
    #ARGONTWO_OPT=' --with-password-argon2=/usr/local'
    ARGONTWO_OPT=' --with-password-argon2'
    if [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
      # PHP 7.4 not finding sodium paths
      export ARGON2_CFLAGS='-I/usr/local/include'
      export ARGON2_LIBS="-L/usr/local/${LIBDIR_ARGONSODIUM} -largon2"
    fi
    # clean up older libargon2 versions if they are detected (primary builds only)
    if [[ -z "${CMM_PHP_SLOT:-}" && "$(uname -m)" = 'x86_64' ]] && [[ -f /usr/local/lib/libargon2.so.0 || -f /usr/local/lib/libargon2.so || -f /usr/local/lib/libargon2.a ]]; then
      rm -f /usr/local/lib/libargon2.so
      rm -f /usr/local/lib/libargon2.so.0
      rm -f /usr/local/lib/libargon2.a
    fi
    if [[ -z "${CMM_PHP_SLOT:-}" && "$(uname -m)" = 'x86_64' ]] && [[ -f /usr/lib/libargon2.so || -f /usr/lib/libargon2.so.0 ]]; then
      rm -f /usr/lib/libargon2.so.0
      rm -f /usr/lib/libargon2.so
    fi
    # if [[ "$CENTOS_SEVEN" = '7' && "$(rpm -q libargon2-devel | grep -o libargon2-devel)" = 'libargon2-devel' ]]; then
    #   # remove ancient libargon EPEL package
    #   yum -y remove libargon2-devel libargon2
    # fi
    popd
  fi
  if [[ "$PHP_LIBZIP" = [yY] || "$PHP_ARGON" = [yY] ]] && [[ -f "/usr/local/${LIBDIR_ARGONSODIUM}/libargon2.so" ]]; then
    export ARGON2_CFLAGS='-I/usr/local/include'
    export ARGON2_LIBS="-L/usr/local/${LIBDIR_ARGONSODIUM} -largon2"
  fi
  # if libzip, libsodium or libargon2 libraries still don't exit, disable from php configuration
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
    # LIBSODIUM_SYSTEM=y: EL10 EPEL libsodium in /usr/lib64 instead of /usr/local
    if [[ ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libargon2.so" || ( ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libsodium.so" && "$LIBSODIUM_SYSTEM" != 'y' ) ]]; then
      echo
      echo "disable libzip, libsodium or libargon2 libraries"
      echo
      ARGONTWO_OPT=""
      LIBSODIUM_OPT=""
      LIBZIP_OPT=""
    fi
  else
    if [[ ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libargon2.so" || ! -f "/usr/local/${LIBDIR_ARGONSODIUM}/libsodium.so" || ! -f /usr/local/include/zip.h ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
      echo
      echo "disable libzip, libsodium or libargon2 libraries"
      echo
      ARGONTWO_OPT=""
      LIBSODIUM_OPT=""
      LIBZIP_OPT=""
    fi
  fi
else
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$IMAGEMAGICK_SEVEN" != [yY] ]]; then
    LIBZIP_OPT=' --with-libzip=/opt/remi/libzip/lib64'
  else
    ARGONTWO_OPT=""
    LIBSODIUM_OPT=""
    LIBZIP_OPT=""
  fi
fi
# a missing remi zip.h otherwise only shows up at make: the preset LIBZIP_CFLAGS
# skips PHP configure's pkg-config check; a system /usr/include/zip.h still builds
if [[ "$LIBZIP_CFLAGS" = *'/opt/remi/libzip/include'* && ! -f /opt/remi/libzip/include/zip.h && ! -f /usr/include/zip.h ]]; then
  echo "ERROR: zip.h not found in /opt/remi/libzip/include or /usr/include; installation stopped." >&2
  echo "ERROR: reinstall it with: yum -y reinstall remi-libzip-devel --enablerepo=remi (use install if not installed)" >&2
  { PHPCONFIGURE_ERR=1; return 1; }
fi

# key on PHPVER_ID, the PHP being built; PHPMVER is the default PHP_VERSION, not a menu 5 target
# CentOS 6: install_libgd_external builds nothing and system gd-devel 2.0.34 fails gdlib >= 2.1.0, so use bundled GD
if [[ "$CENTOS_SIX" -ne '6' && "$PHP_LIBGD_EXTERNAL" = [yY] ]] && [[ "$PHPVER_ID" -ge '70400' ]]; then
  LIBGD_EXT_OPT=' --with-external-gd'
  # a PHP slot build links the installed libgd instead of rebuilding it under the primary PHP
  if [[ -n "${CMM_PHP_SLOT:-}" && -f "/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib/libgd.so" ]]; then
    export GDLIB_CFLAGS="-I/usr/local/libgd/${LIBGD_EXTERNAL_VER}/include"
    export GDLIB_LIBS="-L/usr/local/libgd/${LIBGD_EXTERNAL_VER}/lib -lgd"
  else
    install_libgd_external || return $?
  fi
# elif [[ "$PHP_LIBGD_EXTERNAL" = [yY] ]] && [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' ]]; then
#   install_libgd_external
#   LIBGD_EXTERNAL_PATH="=/usr/local/libgd/${LIBGD_EXTERNAL_VER}"
else
  LIBGD_EXT_OPT=''
fi

if [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ "$PHP_LIBXML" = [yY] || "$PHPVER_ID" -ge '80400' ]] && [[ "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  libxml_install
fi

if [[ "$INITIALINSTALL" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPVER_ID" -ge '80000' ]]; then
  # https://raw.githubusercontent.com/php/php-src/PHP-7.4/UPGRADING
  ZIPOPT='--with-zip'
  PHPGDOPT='--enable-gd'
  PHPFREETYPEOPT='--with-freetype'
  PHPJPEGOPT='--with-jpeg'
  PHPXPMOPT='--with-xpm'
elif [[ "$INITIALINSTALL" = [yY] ]]; then
  #statements
  ZIPOPT='--enable-zip'
  PHPGDOPT="--with-gd${LIBGD_EXTERNAL_PATH}"
  PHPFREETYPEOPT="--with-freetype-dir=${PLIBDIR}"
  PHPJPEGOPT="--with-jpeg-dir=${PLIBDIR}"
  PHPXPMOPT="--with-xpm-dir=${PLIBDIR}"
fi

if [[ "$INITIALINSTALL" != [yY] ]] && [[ "$PHPMUVER" = '7.4' || "$PHPMUVER" = '8.0' || "$PHPMUVER" = '8.1' || "$PHPVER_ID" -ge '80000' ]]; then
  # https://raw.githubusercontent.com/php/php-src/PHP-7.4/UPGRADING
  ZIPOPT='--with-zip'
  PHPGDOPT='--enable-gd'
  PHPFREETYPEOPT='--with-freetype'
  PHPJPEGOPT='--with-jpeg'
  PHPXPMOPT='--with-xpm'
elif [[ "$INITIALINSTALL" != [yY] ]]; then
  ZIPOPT='--enable-zip'
  PHPGDOPT="--with-gd${LIBGD_EXTERNAL_PATH}"
  PHPFREETYPEOPT="--with-freetype-dir=${PLIBDIR}"
  PHPJPEGOPT="--with-jpeg-dir=${PLIBDIR}"
  PHPXPMOPT="--with-xpm-dir=${PLIBDIR}"
fi

# without this a missing zip.h only shows up at make: the preset LIBZIP_CFLAGS skips
# PHP configure's pkg-config check
if [[ "$CENTOS_SIX" -eq '6' && "$ZIPOPT" = '--with-zip' ]]; then
  if ! libzip_install_centossix; then
    echo "ERROR: libzip build for the PHP zip extension failed on CentOS 6; installation stopped." >&2
    { PHPCONFIGURE_ERR=1; return 1; }
  fi
fi

if [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
  # ensure libpng-devel paths are found by PHP 7.4+
  if [ -f /usr/bin/libpng-config ]; then
    PHP_PNG_SUFFIX=$(/usr/bin/libpng-config --libs)
    echo
    echo "set PNG_CFLAGS and PNG_LIBS"
    echo "export PNG_CFLAGS='-I/usr/include'"
    export PNG_CFLAGS='-I/usr/include'
    echo "export PNG_LIBS='-L/usr/lib64 ${PHP_PNG_SUFFIX}'"
    export PNG_LIBS="-L/usr/lib64 ${PHP_PNG_SUFFIX}"
    echo
    ls -lAhrt /usr/include | grep -i png
    echo
    ls -lAhrt /usr/lib64 | grep -i png
    echo
  else
    echo
    echo "error: /usr/bin/libpng-config not found"
    echo "libpng-devel not installed"
    echo
    yum -y install libpng libpng-devel
    echo
  fi
fi

if [[ "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]] && [[ "$CLANG_PHP" != [yY] ]]; then
  enable_gcc_toolset15 || { PHPCONFIGURE_ERR=1; return 1; }
  # GCC 15 defaults to C23; preserve the previous C dialect, never CXXFLAGS.
  if [[ " $CFLAGS " != *' -std='* ]]; then
    export CFLAGS="$CFLAGS -std=gnu17"
  fi
  # PHP 7.x configure probes use implicit int, an error since GCC 14, which
  # silently drops checks like dlopen in -ldl on EL8 and breaks the FFI build.
  if [[ "$PHPVER_ID" -lt '80000' && " $CFLAGS " != *' -fpermissive '* ]]; then
    export CFLAGS="$CFLAGS -fpermissive"
  fi
fi

php_pcrejit_stacksize
pgo_version_edit
echo
echo "Using GCC $(gcc -dumpversion)"
echo

if [[ "$FPM_PHPFPM_RPM" = [yY] && "$INITIALINSTALL" = [yY] && "$CENTOS_SEVEN" -eq '7' ]]; then
  # experimental initial install PHP-FPM custom RPM build
  echo
  echo "Skip PHP-FPM configure..."
  echo "FPM_PHPFPM_RPM=$FPM_PHPFPM_RPM"
  PHPCONFIGURE_ERR=0
else
  if [[ "$PHP_SECURED" = [yY] ]]; then
    PHP_BEFORE_CONFIGURE_CFLAGS="$CFLAGS"
    echo "export CFLAGS=\"$CFLAGS -fstack-protector-strong -fPIC\""
    export CFLAGS="$CFLAGS -fstack-protector-strong -fPIC"
    echo "export CPPFLAGS=\"$CPPFLAGS -D_FORTIFY_SOURCE=2\""
    export CPPFLAGS="$CPPFLAGS -D_FORTIFY_SOURCE=2"
    echo "export ICU_CFLAGS='-fPIC'"
    export ICU_CFLAGS='-fPIC'
    echo "export LIBSODIUM_CFLAGS='-fPIC'"
    export LIBSODIUM_CFLAGS='-fPIC'
    echo "export LIBZIP_CFLAGS=\"$LIBZIP_CFLAGS -fPIC\""
    export LIBZIP_CFLAGS="$LIBZIP_CFLAGS -fPIC"
    # PHP 8.6+ configure rejects Libtool's --with-pic and takes --enable-pic instead
    if [[ "$PHPVER_ID" -ge '80600' ]]; then
      PHP_PICOPT=' --enable-pic'
    else
      PHP_PICOPT=' --with-pic'
    fi
    if [[ "$PHP_SECURED_PIE" = [yY] ]]; then
      echo "export PHP_LDFLAGS=\"$PHP_LDFLAGS -Wl,-z,relro,-z,now -pie${PHP_FLTO_LDFLAGS}${LIBGD_RPATH}${LIBZIP_RPATH}\""
      export PHP_LDFLAGS="$PHP_LDFLAGS -Wl,-z,relro,-z,now -pie${PHP_FLTO_LDFLAGS}${LIBGD_RPATH}${LIBZIP_RPATH}"
    else
      echo "export PHP_LDFLAGS=\"$PHP_LDFLAGS -Wl,-z,relro,-z,now${PHP_FLTO_LDFLAGS}${LIBGD_RPATH}${LIBZIP_RPATH}\""
      export PHP_LDFLAGS="$PHP_LDFLAGS -Wl,-z,relro,-z,now${PHP_FLTO_LDFLAGS}${LIBGD_RPATH}${LIBZIP_RPATH}"
    fi
    checksec_check
  fi

  if [[ "$PHP_CUSTOMSSL" = [yY] ]] && [[ "$PHPMVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMVER" = '8.4' ]]; then
    PHP_CUSTOMSSL_PKG_CONFIG_PATH="${OPENSSL_CUSTOMPATH}/lib/pkgconfig"
    PHP_CUSTOMSSL_LD_LIBRARY_PATH="${OPENSSL_CUSTOMPATH}/lib:"
  else
    PHP_CUSTOMSSL_PKG_CONFIG_PATH=""
    PHP_CUSTOMSSL_LD_LIBRARY_PATH=""
  fi

  # ensure any attempts of building custom curl version that is 
  # located at /usr/local/ or /usr prefix won't 
  # conflict and impact php-fpm builds
  if [[ "$ENSURE_SYSTEM_PHP_CURL_USED" = [yY] && "$PHP_CUSTOM_CURL" != [yY] ]]; then
    export CURL_CONFIG="/usr/bin/curl-config"
    export CURL_CFLAGS="-I/usr/include"
    export CURL_LIBS="-L/usr/lib64 -lcurl"
    CURL_SYSTEM_PREFIX='=/usr'
    PHP_OPENSSL_CURL_OPT=""
    if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
      CURL_PHP_PKG_CONFIG_PATH="/usr/lib64/pkgconfig:"
    else
      CURL_PHP_PKG_CONFIG_PATH=":/usr/lib64/pkgconfig:"
    fi
    CURL_PHP_LD_LIBRARY_PATH=":/usr/lib64:"
    # CURL_CUSTOM_FLAGS=' CURL_CFLAGS="-I/usr/include" CURL_LIBS="-L/usr/lib64 -lcurl"'
    # Reorder PATH to prioritize system binaries while keeping gcc-toolset
    # OLD_PATH="$PATH"
    # PATH="/usr/bin:/usr/sbin:/bin:/sbin:$(echo $PATH | sed -e 's|/usr/bin||g' -e 's|/usr/sbin||g' -e 's|/bin||g' -e 's|/sbin||g' -e 's|::*|:|g' -e 's|^:||' -e 's|:$||')"
  fi

  # only allow custom curl compiles for EL9 + PHP 7.4+ or EL7/EL8 + PHP 7.4+
  # EL9 + PHP 7.4 or 8.0 always builds custom curl (compile_custom_curl picks its OpenSSL); a
  # failed curl build stops the PHP build rather than falling back to the system libcurl
  if [[ "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' ||"$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80100' ]]; then
    compile_custom_curl || return 1
  elif [[ "$CENTOS_NINE" -eq '9' ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' ||"$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80100' ]]; then
    compile_custom_curl || return 1
  elif [[ "$CENTOS_EIGHT" -eq '8' ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' ||"$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
    compile_custom_curl || return 1
  elif [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' ||"$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
    compile_custom_curl || return 1
  fi

  if [[ "$MDB_INSTALL" = [yY] || "$MYSQL_INSTALL" = [yY] ]]; then
    echo "1"
    echo "LD_LIBRARY_PATH=${PHP_LIBXML_LD_LIBRARY_PATH}${LIBZIP_LD_PATH}${PHP_CUSTOMSSL_LD_LIBRARY_PATH}${CURL_PHP_LD_LIBRARY_PATH}/usr/local/${LIBDIR} PKG_CONFIG_PATH=\"${LIBGD_PKG_CONFIG_PATH}${PHP_LIBXML_PKG_CONFIG_PATH}${LIBZIP_PKG_CONFIG_PATH}${CURL_PHP_PKG_CONFIG_PATH}/usr/local/${LIBDIR}/pkgconfig:${PHP_CUSTOMSSL_PKG_CONFIG_PATH}\" ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy${PHPENCHANTOPT} --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}${CMM_PHP_SLOT:+ --prefix=/usr/local/php${CMM_PHP_SLOT} --with-config-file-scan-dir=/etc/centminmod/php${CMM_PHP_SLOT}.d}"
    LD_LIBRARY_PATH=${PHP_LIBXML_LD_LIBRARY_PATH}${LIBZIP_LD_PATH}${PHP_CUSTOMSSL_LD_LIBRARY_PATH}${CURL_PHP_LD_LIBRARY_PATH}/usr/local/${LIBDIR} PKG_CONFIG_PATH="${LIBGD_PKG_CONFIG_PATH}${PHP_LIBXML_PKG_CONFIG_PATH}${LIBZIP_PKG_CONFIG_PATH}${CURL_PHP_PKG_CONFIG_PATH}/usr/local/${LIBDIR}/pkgconfig:${PHP_CUSTOMSSL_PKG_CONFIG_PATH}" ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy${PHPENCHANTOPT} --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}${CMM_PHP_SLOT:+ --prefix=/usr/local/php${CMM_PHP_SLOT} --with-config-file-scan-dir=/etc/centminmod/php${CMM_PHP_SLOT}.d}
  # elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHP_SECURED_PIE" = [yY] ]]; then
  #   echo "2 PIE"
  #   echo "LD_LIBRARY_PATH=${PHP_LIBXML_LD_LIBRARY_PATH}${LIBZIP_LD_PATH}${PHP_CUSTOMSSL_LD_LIBRARY_PATH}${CURL_PHP_LD_LIBRARY_PATH}/usr/local/${LIBDIR} PKG_CONFIG_PATH=\"${LIBGD_PKG_CONFIG_PATH}${PHP_LIBXML_PKG_CONFIG_PATH}${LIBZIP_PKG_CONFIG_PATH}${CURL_PHP_PKG_CONFIG_PATH}/usr/local/${LIBDIR}/pkgconfig:${PHP_CUSTOMSSL_PKG_CONFIG_PATH}\" PHP_LDFLAGS=\"$PHP_LDFLAGS -Wl,-z,relro,-z,now -pie\" ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy --with-enchant --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}"
  #   LD_LIBRARY_PATH=${PHP_LIBXML_LD_LIBRARY_PATH}${LIBZIP_LD_PATH}${PHP_CUSTOMSSL_LD_LIBRARY_PATH}${CURL_PHP_LD_LIBRARY_PATH}/usr/local/${LIBDIR} PKG_CONFIG_PATH="${LIBGD_PKG_CONFIG_PATH}${PHP_LIBXML_PKG_CONFIG_PATH}${LIBZIP_PKG_CONFIG_PATH}${CURL_PHP_PKG_CONFIG_PATH}/usr/local/${LIBDIR}/pkgconfig:${PHP_CUSTOMSSL_PKG_CONFIG_PATH}" PHP_LDFLAGS="$PHP_LDFLAGS -Wl,-z,relro,-z,now -pie" ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy --with-enchant --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}
  elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    echo "2"
    echo "LD_LIBRARY_PATH=${PHP_LIBXML_LD_LIBRARY_PATH}${LIBZIP_LD_PATH}${PHP_CUSTOMSSL_LD_LIBRARY_PATH}${CURL_PHP_LD_LIBRARY_PATH}/usr/local/${LIBDIR} PKG_CONFIG_PATH=\"${LIBGD_PKG_CONFIG_PATH}${PHP_LIBXML_PKG_CONFIG_PATH}${LIBZIP_PKG_CONFIG_PATH}${CURL_PHP_PKG_CONFIG_PATH}/usr/local/${LIBDIR}/pkgconfig:${PHP_CUSTOMSSL_PKG_CONFIG_PATH}\" ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy${PHPENCHANTOPT} --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}${CMM_PHP_SLOT:+ --prefix=/usr/local/php${CMM_PHP_SLOT} --with-config-file-scan-dir=/etc/centminmod/php${CMM_PHP_SLOT}.d}"
    LD_LIBRARY_PATH=${PHP_LIBXML_LD_LIBRARY_PATH}${LIBZIP_LD_PATH}${PHP_CUSTOMSSL_LD_LIBRARY_PATH}${CURL_PHP_LD_LIBRARY_PATH}/usr/local/${LIBDIR} PKG_CONFIG_PATH="${LIBGD_PKG_CONFIG_PATH}${PHP_LIBXML_PKG_CONFIG_PATH}${LIBZIP_PKG_CONFIG_PATH}${CURL_PHP_PKG_CONFIG_PATH}/usr/local/${LIBDIR}/pkgconfig:${PHP_CUSTOMSSL_PKG_CONFIG_PATH}" ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy${PHPENCHANTOPT} --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}${CMM_PHP_SLOT:+ --prefix=/usr/local/php${CMM_PHP_SLOT} --with-config-file-scan-dir=/etc/centminmod/php${CMM_PHP_SLOT}.d}
  # elif [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ "$PHP_SECURED_PIE" = [yY] ]]; then
  #   echo "3 PIE"
  #   echo "PHP_LDFLAGS=\"$PHP_LDFLAGS -Wl,-z,relro,-z,now -pie\" ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy --with-enchant --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}"
  #   PHP_LDFLAGS="$PHP_LDFLAGS -Wl,-z,relro,-z,now -pie" ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy --with-enchant --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}
  else
    echo "3"
    echo "../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy${PHPENCHANTOPT} --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}${CMM_PHP_SLOT:+ --prefix=/usr/local/php${CMM_PHP_SLOT} --with-config-file-scan-dir=/etc/centminmod/php${CMM_PHP_SLOT}.d}"
    ../configure --enable-fpm${OPCACHEOPT}${PHPINTLOPT}${PCNTLOPT}${MCRYPT}${RECODEOPT}${SNMPOPT}${PHPEMBEDOPT}${PHPLTOOPT} --with-mhash ${ZLIBPHP_OPT} --with-gettext --enable-exif ${ZIPOPT} --with-bz2 --enable-soap --enable-sockets --enable-sysvmsg --enable-sysvsem --enable-sysvshm --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock --with-curl${CURL_SYSTEM_PREFIX}${PHP_OPENSSL_CURL_OPT}${CURL_CUSTOM_FLAGS} ${PHPGDOPT}${LIBGD_EXT_OPT}${PHP_LIBAVIF_OPT} --with-xmlrpc --enable-bcmath --enable-calendar${FTPEXTOPT} --enable-gd-native-ttf ${PHPFREETYPEOPT} ${PHPJPEGOPT} --with-png-dir=${PLIBDIR} ${PHPXPMOPT}${LIBVPXOPT}${TLIBOPT} --enable-shmop --with-pear --enable-mbstring $PHP_OPENSSLOPT --with-mysql=mysqlnd --with-libdir=${LIBDIR} --with-mysqli=mysqlnd --enable-pdo${PDOSQLLITE_OPT} --with-pdo-mysql=mysqlnd${MSSQLOPT} --enable-inline-optimization${IMAPOPT} --with-kerberos --with-readline --with-libedit --with-gmp --with-pspell --with-tidy${PHPENCHANTOPT} --with-fpm-user=nginx --with-fpm-group=nginx${FILEINFOOPT}${SQLLITEOPT}${LDAPOPT}${PDOPGSQL_OPT}${OPCACHEHUGEPAGES_OPT}${PHP_PICOPT} --with-config-file-scan-dir=${CONFIGSCANDIR}${PHPDEBUGOPT}${FPMSYSTEMD_INTEGRATEOPT}${FFI_OPT}${SWOOLE_OPT}${LIBZIP_OPT}${ARGONTWO_OPT}${LIBSODIUM_OPT}${PHP_EXTRAOPTS}${CMM_PHP_SLOT:+ --prefix=/usr/local/php${CMM_PHP_SLOT} --with-config-file-scan-dir=/etc/centminmod/php${CMM_PHP_SLOT}.d}
  fi
  PHPCONFIGURE_ERR=$?
fi
if [[ "$PHPCONFIGURE_ERR" -ne 0 ]]; then
  return "$PHPCONFIGURE_ERR"
fi
sar_call

if [[ "$PHP_PGO" = [yY] && "${PHP_PGO_TRAINER:-legacy}" != legacy ]]; then
  php_trainer_check_build || return 1
elif [[ "$PHP_PGO" = [yY] ]]; then
  if [ -d /opt/php-pgo-data ]; then
    # clear old PGO profiling data first
    rm -rf /opt/php-pgo-data
  fi
  sed -i 's|PROF_FLAGS=-fprofile-generate|PROF_FLAGS="-fprofile-generate=/opt/php-pgo-data -fprofile-dir=/opt/php-pgo-data"|' Makefile
  sed -i 's|PROF_FLAGS=-fprofile-use|PROF_FLAGS="-fprofile-use=/opt/php-pgo-data -fprofile-dir=/opt/php-pgo-data -fprofile-correction"|' Makefile
fi
if [[ "${PHP_BOLT:-n}" = [yY] ]]; then
  php_trainer_bolt_flags || return 1
fi
if [[ "$IMAGEMAGICK_SEVEN" = [yY] ]]; then
  # rogue buggy rpath is set when PHP 8.3+ used with ImageMagick7 builds
  # causing PHP 8.3+ to not properly find the correct libzip headers and library
  # it incorrectly adds the following as first priority path:
  # -Wl,-rpath,/usr/lib64/../lib64 -L/usr/lib64/../lib64 
  sed -i -e 's/-Wl,-rpath,\/usr\/lib64\/\.\.\/lib64 //g' -e 's/-L\/usr\/lib64\/\.\.\/lib64 //g' Makefile
  sed -i '/^PHP_RPATHS/s#-R /usr/lib64/\.\./lib64 ##g' Makefile
else
  sed -i -e 's/-Wl,-rpath,\/usr\/lib64\/\.\.\/lib64 //g' -e 's/-L\/usr\/lib64\/\.\.\/lib64 //g' Makefile
  sed -i '/^PHP_RPATHS/s#-R /usr/lib64/\.\./lib64 ##g' Makefile
fi
  # only initial install needs to run make, make install
  # via funct_phpconfigure function otherwise upgrade php
  # routines do make, make install via inc/php_upgrade.inc
  if [[ "$FPM_PHPFPM_RPM" = [yY] && "$INITIALINSTALL" = [yY] && "$CENTOS_SEVEN" -eq '7' ]]; then
    # experimental initial install PHP-FPM custom RPM build
    if [[ "$PHPMVER" = '7.4' ]]; then
      echo
      echo "install PHP-FPM 7.4 custom RPM"
      echo
      wget${ipv_forceopt_wget} ${LOCALCENTMINMOD_MIRROR}/centminmodparts/phpfpm-rpm/phpfpm-custom-7.4.30-1.el7.x86_64.rpm -O "$DIR_TMP/phpfpm-custom-7.4.30-1.el7.x86_64.rpm"
      yum -y localinstall "$DIR_TMP/phpfpm-custom-7.4.30-1.el7.x86_64.rpm"
      echo
    elif [[ "$PHPMVER" = '8.0'  ]]; then
      echo
      echo "install PHP-FPM 8.0 custom RPM"
      echo
      wget${ipv_forceopt_wget} ${LOCALCENTMINMOD_MIRROR}/centminmodparts/phpfpm-rpm/phpfpm-custom-8.0.20-1.el7.x86_64.rpm -O "$DIR_TMP/phpfpm-custom-8.0.20-1.el7.x86_64.rpm"
      yum -y localinstall "$DIR_TMP/phpfpm-custom-8.0.20-1.el7.x86_64.rpm"
      echo
    elif [[ "$PHPMVER" = '8.1' ]]; then
      echo
      echo "install PHP-FPM 8.1 custom RPM"
      echo
      wget${ipv_forceopt_wget} ${LOCALCENTMINMOD_MIRROR}/centminmodparts/phpfpm-rpm/phpfpm-custom-8.1.7-1.el7.x86_64.rpm -O "$DIR_TMP/phpfpm-custom-8.1.7-1.el7.x86_64.rpm"
      yum -y localinstall "$DIR_TMP/phpfpm-custom-8.1.7-1.el7.x86_64.rpm"
      echo
    fi
  elif [[ "$INITIALINSTALL" = [yY] ]]; then
    echo
    echo "php_configure.inc make${MAKETHREADS_PHP}"
    echo "PHP_PGO = $PHP_PGO"
    if [[ "$PHP_PGO" = [yY] && "${PHP_PGO_TRAINER:-legacy}" != legacy ]]; then
        php_trainer_build initial || return 1
        CMM_PHP_OPT_PAIR_READY=y
    elif [[ "$PHP_PGO" = [yY] ]] && [[ "$PHPMVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
        # get cpu core to fix for PGO training for optimal cpu cache access
        pgo_cpurange=$(echo $(($(nproc)-1)))
        pgo_cpulist=$(seq 1 $pgo_cpurange)
        echo "make${MAKETHREADS_PHP} prof-gen"
        time make${MAKETHREADS_PHP} prof-gen || { echo "ERROR: PHP PGO prof-gen failed; installation stopped." >&2; return 1; }
        if [ ! -d "$DIR_TMP/php_pgo_training_scripts" ]; then
            pushd "$DIR_TMP"
            time git clone -b cmm https://github.com/centminmod/php_pgo_training_scripts php_pgo_training_scripts
            #time git clone https://github.com/01org/php_pgo_training_scripts php_pgo_training_scripts
            popd
            GET_ROOT_PASS=$(awk -F "=" '/password/ {print $2}' /root/.my.cnf | sed -e "s|'||g")
            echo "ls -lah $DIR_TMP/php_pgo_training_scripts"
            ls -lah "$DIR_TMP/php_pgo_training_scripts"
            chmod 600 "$DIR_TMP/php_pgo_training_scripts/constants.php"
            sed -i "s|define('DB_PASSWORD', 'root');|define('DB_PASSWORD', '$GET_ROOT_PASS');|" "$DIR_TMP/php_pgo_training_scripts/constants.php"
            ./sapi/cli/php "$DIR_TMP/php_pgo_training_scripts/init.php"

            if [ -f ./sapi/cgi/php ]; then
              echo "time ./sapi/cgi/php ../Zend/bench.php"
              time ./sapi/cgi/php ../Zend/bench.php
              echo "time ./sapi/cgi/php ../Zend/micro_bench.php"
              time ./sapi/cgi/php ../Zend/micro_bench.php
            fi

            echo "time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ../Zend/bench.php"
            time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ../Zend/bench.php
            echo "time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ../Zend/micro_bench.php"
            time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ../Zend/micro_bench.php
            echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$DIR_TMP/php_pgo_training_scripts/index.php""
            time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$DIR_TMP/php_pgo_training_scripts/index.php"
            if [ -f "$PHPPGO_INDEXPATH" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_TWO" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_TWO""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_TWO" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_THREE" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_THREE""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_THREE" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_FOUR" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_FOUR""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_FOUR" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_FIVE" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_FIVE""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_FIVE" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_SIX" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_SIX""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_SIX" >/dev/null
            fi
            echo "pgophpbench"
            pgophpbench
            if [ -f "${DIR_TMP}/phpbench/phpbench.php" ]; then
              echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ${DIR_TMP}/phpbench/phpbench.php"
              time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "${DIR_TMP}/phpbench/phpbench.php"
              if [ -f ./sapi/cgi/php ]; then
                echo "./sapi/cgi/php ${DIR_TMP}/phpbench/phpbench.php"
                time ./sapi/cgi/php "${DIR_TMP}/phpbench/phpbench.php"
              fi
            fi
            if [ -f /opt/phpbench/detailed_benchmark.php ]; then
              echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} /opt/phpbench/detailed_benchmark.php"
              time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} /opt/phpbench/detailed_benchmark.php
              if [ -f ./sapi/cgi/php ]; then
                echo "./sapi/cgi/php /opt/phpbench/detailed_benchmark.php"
                time ./sapi/cgi/php /opt/phpbench/detailed_benchmark.php
              fi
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
            chmod 600 "$DIR_TMP/php_pgo_training_scripts/constants.php"
            sed -i "s|define('DB_PASSWORD', 'root');|define('DB_PASSWORD', '$GET_ROOT_PASS');|" "$DIR_TMP/php_pgo_training_scripts/constants.php"
            ./sapi/cli/php "$DIR_TMP/php_pgo_training_scripts/init.php"

            if [ -f ./sapi/cgi/php ]; then
              echo "time ./sapi/cgi/php ../Zend/bench.php"
              time ./sapi/cgi/php ../Zend/bench.php
              echo "time ./sapi/cgi/php ../Zend/micro_bench.php"
              time ./sapi/cgi/php ../Zend/micro_bench.php
            fi

            echo "time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ../Zend/bench.php"
            time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ../Zend/bench.php
            echo "time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ../Zend/micro_bench.php"
            time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ../Zend/micro_bench.php
            echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$DIR_TMP/php_pgo_training_scripts/index.php""
            time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$DIR_TMP/php_pgo_training_scripts/index.php"
            if [ -f "$PHPPGO_INDEXPATH" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_TWO" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_TWO""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_TWO" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_THREE" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_THREE""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_THREE" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_FOUR" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_FOUR""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_FOUR" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_FIVE" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_FIVE""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_FIVE" >/dev/null
            fi
            if [ -f "$PHPPGO_INDEXPATH_SIX" ]; then
                echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_SIX""
                time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "$PHPPGO_INDEXPATH_SIX" >/dev/null
            fi
            echo "pgophpbench"
            pgophpbench
            if [ -f "${DIR_TMP}/phpbench/phpbench.php" ]; then
              echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} ${DIR_TMP}/phpbench/phpbench.php"
              time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} "${DIR_TMP}/phpbench/phpbench.php"
              if [ -f ./sapi/cgi/php ]; then
                echo "./sapi/cgi/php ${DIR_TMP}/phpbench/phpbench.php"
                time ./sapi/cgi/php "${DIR_TMP}/phpbench/phpbench.php"
              fi
            fi
            if [ -f /opt/phpbench/detailed_benchmark.php ]; then
              echo "./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} /opt/phpbench/detailed_benchmark.php"
              time ./sapi/cgi/php-cgi -T${PHP_PGO_TRAINRUNS} /opt/phpbench/detailed_benchmark.php
              if [ -f ./sapi/cgi/php ]; then
                echo "./sapi/cgi/php /opt/phpbench/detailed_benchmark.php"
                time ./sapi/cgi/php /opt/phpbench/detailed_benchmark.php
              fi
            fi
        fi
        # put the DB_PASSWORD placeholder back and drop stashes from earlier
        # runs (git stash above saved the edited file), so the MySQL root
        # password doesn't stay in the clone or its .git objects
        if [ -d "$DIR_TMP/php_pgo_training_scripts/.git" ]; then
          pushd "$DIR_TMP/php_pgo_training_scripts" >/dev/null
          git checkout -- constants.php
          git stash clear
          git gc --prune=now --quiet
          popd >/dev/null
        fi
        echo "make prof-clean"
        time make prof-clean || { echo "ERROR: PHP PGO prof-clean failed; installation stopped." >&2; return 1; }
        echo "make${MAKETHREADS_PHP} prof-use"
        time make${MAKETHREADS_PHP} prof-use || { echo "ERROR: PHP PGO prof-use failed; installation stopped." >&2; return 1; }
    else
        echo "make${MAKETHREADS_PHP}"
        time make${MAKETHREADS_PHP} || return $?
    fi

    sar_call
    echo

    if [[ "$PHPMAKETEST" = [yY] ]]; then
      time make TEST_PHP_ARGS="-j$(nproc) -q" test | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}-php-initial-install-make-test.log"
      sar_call
    fi
    
    if [[ "$CMM_PHP_BOLT_FLAGS" = y ]]; then
      php_trainer_bolt || return $?
    fi
    echo "php_configure.inc make install"
    if [[ "$FPM_PHPFPM_INSTALLDIR_ENABLE" = [yY] ]]; then
      [[ "$FPM_PHPFPM_INSTALLDIR" = /* && ! "$FPM_PHPFPM_INSTALLDIR" =~ ^/+$ && "$FPM_PHPFPM_INSTALLDIR" != *$'\n'* ]] || return 1
      echo
      rm -rf "$FPM_PHPFPM_INSTALLDIR" || return $?
      mkdir -p "$FPM_PHPFPM_INSTALLDIR" || return $?
      echo "time make install INSTALL_ROOT=$FPM_PHPFPM_INSTALLDIR"
      time make install INSTALL_ROOT="$FPM_PHPFPM_INSTALLDIR"
      FPM_PHPFPM_INSTALLDIR_ERR=$?
      [[ "$FPM_PHPFPM_INSTALLDIR_ERR" -eq 0 ]] || return "$FPM_PHPFPM_INSTALLDIR_ERR"
      if [[ "$STRIPPHP" = [yY] && "$PHPDEBUGMODE" != [yY] ]]; then
          echo
          echo "strip PHP binary..."
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php-cgi
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/sbin/php-fpm
          echo
          strip -s ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php || return $?
          if [[ -f ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php-cgi ]]; then strip -s ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php-cgi || return $?; fi
          strip -s ${FPM_PHPFPM_INSTALLDIR}/usr/local/sbin/php-fpm || return $?
          echo
          echo "after strip PHP binary..."
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/bin/php-cgi
          ls -lah ${FPM_PHPFPM_INSTALLDIR}/usr/local/sbin/php-fpm
          echo
      fi
    fi
    if [[ "${CMM_PHP_OPT_PAIR_READY:-n}" = y ]]; then
        time cmm_php_optimized_install || return $?
    else
        time make install || return 1
    fi
    sar_call
   
    if [[ "${CMM_PHP_OPT_PAIR_READY:-n}" != y && "$STRIPPHP" = [yY] && "$PHPDEBUGMODE" != [yY] ]]; then
        echo
        echo "strip PHP binary..."
        ls -lah /usr/local/bin/php
        ls -lah /usr/local/bin/php-cgi
        ls -lah /usr/local/sbin/php-fpm
        echo
        echo "backup before strip PHP binary..."
        \cp -af /usr/local/bin/php /usr/local/bin/php-b4strip || return $?
        if [[ -f /usr/local/bin/php-cgi ]]; then \cp -af /usr/local/bin/php-cgi /usr/local/bin/php-cgi-b4strip || return $?; fi
        \cp -af /usr/local/sbin/php-fpm /usr/local/sbin/php-fpm-b4strip || return $?
        strip_php_binary /usr/local/bin/php || return $?
        if [[ -f /usr/local/bin/php-cgi ]]; then strip_php_binary /usr/local/bin/php-cgi || return $?; fi
        strip_php_binary /usr/local/sbin/php-fpm || return $?
        echo
        echo "after strip PHP binary..."
        ls -lah /usr/local/bin/php
        ls -lah /usr/local/bin/php-cgi
        ls -lah /usr/local/sbin/php-fpm
        echo
    fi
  fi
  if [ -f config.log ]; then
    gzip -c config.log > "${CENTMINLOGDIR}/php-compile-config-${DT}.log.gz"
  fi

if [[ "$CLANG_PHP" = [yY] ]]; then
    unset CC
    unset CXX
    #unset CFLAGS
    #unset CCACHE_CPP2
    export CC="ccache /usr/bin/gcc"
    export CXX="ccache /usr/bin/g++"
    # PLACEHOLDER FOR CLAGS FOR PHP
    # CFLAGS=
fi

if [[ "$GCCINTEL_PHP" = [yY] ]]; then
  if [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    unset CFLAGS
    unset CXXFLAGS
  elif [[ "$(uname -m)" != 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' ]] && [[ "$CLANG_PHP" = [nN] ]]; then
    unset CFLAGS
    unset CXXFLAGS
  fi
fi

if [[ "$PHP_SECURED" = [yY] && "$PHP_SECURED_PIE" = [yY] ]]; then
    # export CFLAGS="$PHP_BEFORE_CONFIGURE_CFLAGS"
    unset CPPFLAGS
elif [[ "$PHP_SECURED" = [yY] && "$PHP_SECURED_PIE" != [yY] ]]; then
    unset CPPFLAGS
fi

# unset_intelflags

# check if php was in fact installed

if [[ ! -s /usr/local/bin/phpize ]]; then
  cecho "----------------------------------------------------------------------------------" $boldyellow
  echo "PHP was not installed properly"
  cecho "----------------------------------------------------------------------------------" $boldyellow
  #checklogdetails
  #exit
fi

}
