#############################################################
# phpimap_source_install
# Compile uw-imap from source against custom OpenSSL
# Required for CentOS 7 when PHP_CUSTOMSSL_FORCE='y' to avoid
# symbol conflicts between system OpenSSL 1.0.2 and custom OpenSSL 1.1.1w
#############################################################
phpimap_source_install() {
  echo "----------------------------------------------------------------------"
  echo "Compiling uw-imap-2007f from source against custom OpenSSL"
  echo "Required to avoid symbol conflicts with system OpenSSL 1.0.2"
  echo "----------------------------------------------------------------------"

  # Save current directory to restore later
  local IMAP_SAVED_PWD="$(pwd)"

  cd "$DIR_TMP"

  # Download uw-imap source with Fedora patches (includes OpenSSL 1.1 compatibility)
  if [ ! -f imap-2007f-patched.tar.gz ]; then
    wget -O imap-2007f-patched.tar.gz https://github.com/uw-imap/imap/archive/refs/tags/patches-FD29-RPM.tar.gz
  fi

  # Clean up any existing extracted directory to ensure fresh compilation
  rm -rf imap-patches-FD29-RPM

  tar xzf imap-2007f-patched.tar.gz
  cd imap-patches-FD29-RPM

  # Fedora patches (patches-FD29-RPM tag) already include OpenSSL 1.1.x compatibility
  # via patch 1006_openssl1.1_autoverify.patch which handles X509 struct opacity
  echo "Using Fedora patches from patches-FD29-RPM tag (includes OpenSSL 1.1.x compatibility)"

  # Build for modern Linux (slx) with custom OpenSSL
  echo "Building uw-imap with custom OpenSSL at /opt/openssl..."
  make slx EXTRACFLAGS="-I/opt/openssl/include -fPIC" \
    EXTRALDFLAGS="-L/opt/openssl/lib64 -lssl -lcrypto" \
    SSLTYPE=unix.nopwd SSLDIR=/opt/openssl

  # Install to /opt/uw-imap with c-client subdirectory structure
  # PHP configure expects files in both include/ and c-client/ directories
  echo "Installing to /opt/uw-imap..."
  mkdir -p /opt/uw-imap/{include,lib,c-client}

  # Copy headers to both locations for compatibility
  cp c-client/*.h /opt/uw-imap/include/
  cp c-client/*.h /opt/uw-imap/c-client/

  # Copy library to both locations
  cp c-client/c-client.a /opt/uw-imap/lib/libc-client.a
  cp c-client/c-client.a /opt/uw-imap/c-client/libc-client.a

  # Also copy linkage.c which PHP configure may check for
  cp c-client/linkage.c /opt/uw-imap/c-client/ 2>/dev/null || true

  # Restore original directory before exit
  cd "${IMAP_SAVED_PWD}"

  if [ -f /opt/uw-imap/lib/libc-client.a ]; then
    echo "----------------------------------------------------------------------"
    echo "✓ uw-imap compiled successfully against custom OpenSSL"
    ls -lah /opt/uw-imap/lib/libc-client.a
    echo "----------------------------------------------------------------------"
  else
    echo "----------------------------------------------------------------------"
    echo "✗ ERROR: uw-imap compilation failed"
    echo "----------------------------------------------------------------------"
    exit 1
  fi
}

# EL8+: retry a failed uw-imap-devel install once with fresh repo metadata, then say why
# PHP's IMAP build will fail. An out-of-sync mirror (2026-11-14: Remi remi-safe served
# libc-client 2007f-33 while the remi mirror had only uw-imap-devel 2007f-30) makes dnf
# refuse the pair, and PHP's --with-imap configure later fails with a misleading
# U8T_CANONICAL error.
phpimap_devel_check() {
  local imap_pkgs='libc-client uw-imap-devel' imap_repoopt='--enablerepo=remi'
  rpm -q uw-imap-devel >/dev/null 2>&1 && return 0
  if [[ "$CENTOS_EIGHT" = '8' ]]; then
    imap_pkgs='uw-imap-devel'
    imap_repoopt=''
  fi
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    imap_repoopt='--disablerepo=rpmforge'
  fi
  cecho "uw-imap-devel is not installed, retrying with refreshed repo metadata" $boldyellow
  time yum${CACHESKIP} -y install ${imap_pkgs} ${imap_repoopt} --refresh --setopt=skip_if_unavailable=True
  sar_call
  rpm -q uw-imap-devel >/dev/null 2>&1 && return 0
  cecho "Error: uw-imap-devel could not be installed, so PHP's IMAP extension can't be built." $boldyellow
  cecho "Likely cause: libc-client and uw-imap-devel are at different releases in the enabled repos (an out-of-sync mirror). See the dnf error above." $boldyellow
  cecho "PHP versions before 8.4 will then fail configure with: utf8_mime2text() has new signature, but U8T_CANONICAL is missing" $boldyellow
  cecho "Retry later, or set PHPIMAP='n' in /etc/centminmod/custom_config.inc to build PHP without IMAP." $boldyellow
  return 1
}

phpimap_install() {
  if [[ "$CENTOS_TEN" = '10' && "$PHPIMAP" = [yY] ]]; then
    if [[ $(rpm -q uw-imap-devel >/dev/null 2>&1; echo $?) != '0' ]]; then 
      if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
        time yum${CACHESKIP} -y install libc-client uw-imap-devel --disablerepo=rpmforge
        sar_call
      else
        time yum${CACHESKIP} -y install libc-client uw-imap-devel --enablerepo=remi
        sar_call
      fi
    fi
  elif [[ "$CENTOS_NINE" = '9' && "$PHPIMAP" = [yY] ]]; then
    if [[ $(rpm -q uw-imap-devel >/dev/null 2>&1; echo $?) != '0' ]]; then 
      if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
        time yum${CACHESKIP} -y install libc-client uw-imap-devel --disablerepo=rpmforge
        sar_call
      else
        time yum${CACHESKIP} -y install libc-client uw-imap-devel --enablerepo=remi
        sar_call
      fi
    fi
  elif [[ "$CENTOS_EIGHT" = '8' && "$PHPIMAP" = [yY] ]]; then
    if [[ $(rpm -q uw-imap-devel >/dev/null 2>&1; echo $?) != '0' ]]; then 
      if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
        time yum${CACHESKIP} -y install uw-imap-devel --disablerepo=rpmforge
        sar_call
      else
        time yum${CACHESKIP} -y install uw-imap-devel
        sar_call
      fi
    fi
  elif [[ "$CENTOS_SEVEN" = '7' && "$PHPIMAP" = [yY] ]]; then
    # CentOS 7 + Custom OpenSSL requires source compilation
    if [[ "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
      phpimap_source_install
      export PHP_IMAP_CUSTOM_PATH="/opt/uw-imap"
    else
      # Standard YUM installation for system OpenSSL
      if [[ $(rpm -q uw-imap-devel >/dev/null 2>&1; echo $?) != '0' ]]; then
        if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
          time yum${CACHESKIP} -y install uw-imap-devel --disablerepo=rpmforge
          sar_call
        else
          time yum${CACHESKIP} -y install uw-imap-devel
          sar_call
        fi
      fi
    fi
  else
    if [[ $(rpm -q libc-client-devel >/dev/null 2>&1; echo $?) != '0' && "$PHPIMAP" = [yY] ]]; then 
      if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
        time yum${CACHESKIP} -y install libc-client-devel --disablerepo=rpmforge,epel
        sar_call
      else
        time yum${CACHESKIP} -y install libc-client-devel --disablerepo=epel
        sar_call
      fi
    fi
  fi
  if [[ "$PHPIMAP" = [yY] ]] && [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
    phpimap_devel_check
  fi
}

#############################################################
# PHP 8.4 moved the imap extension out of PHP into PECL. With PHPIMAP='y', PHP 8.4+
# gets it as a shared extension (imap.so + imap.ini), built against the same uw-imap
# c-client that PHP 8.3 and older build in with --with-imap. Initial installs, menu 5
# (a PHP major version change, or a missing imap.ini or imap.so) and PHP slots
# (phpslot, with the slot's php-config and scan dir) run it.
#############################################################
# first line of the imap.ini phpimap_pecl_install writes: menu 5 rewrites or removes only an
# imap.ini that carries it, and never writes or deletes a hand-made one
PHPIMAP_INI_MARKER='; PECL imap from Centmin Mod (PHPIMAP=y): menu 5 rewrites or removes this file'

# status 0 when CONFIGSCANDIR/imap.ini is the one phpimap_pecl_install wrote: the marker is its first line
phpimap_ini_ours() {
  local first
  [[ -f "${CONFIGSCANDIR}/imap.ini" ]] && IFS= read -r first < "${CONFIGSCANDIR}/imap.ini" && [[ "$first" = "$PHPIMAP_INI_MARKER" ]]
}

# status 0 when the PHP under prefix $1 (default: the PHP being built) is thread-safe (ZTS), read
# from that PHP itself, so --enable-zts=no and ZTS turned on by a SAPI both read right
phpimap_zts() {
  [[ "$("${1:-${CMM_PHP_PREFIX:-/usr/local}}/bin/php" -n -r 'echo PHP_ZTS;' 2>/dev/null)" = 1 ]]
}

# status 0 when this PHP loads imap with the php.ini and scan dir PHP-FPM reads, whatever the
# caller's shell points PHP at
phpimap_loads() {
  env -u PHPRC -u PHP_INI_SCAN_DIR "${CMM_PHP_PREFIX:-/usr/local}/bin/php" -r 'exit(extension_loaded("imap") ? 0 : 3);'
}

# a failed build or a module PHP does not load leaves PHP without imap, not with an ini for a
# missing or broken imap.so. A hand-made imap.ini stays, and so does ours while the imap.so
# an earlier build installed for this PHP still loads (a minor update rebuild that fails before
# it installs a new imap.so).
# Status 1 only in a PHP slot build, where phpslot drops the extension or restores the slot
phpimap_pecl_fail() {
  local kept=n
  if phpimap_ini_ours; then
    if [[ -z "${CMM_PHP_SLOT:-}" ]] && phpimap_loads 2>/dev/null; then
      kept=y
    else
      rm -f "${CONFIGSCANDIR}/imap.ini"
    fi
  fi
  cecho "Error: PHPIMAP='y' but the PECL imap extension was not installed: $1" $boldyellow
  [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
  if [[ "$kept" = y ]]; then
    cecho "PHP keeps loading the imap.so an earlier build installed for this PHP version" $boldyellow
  else
    cecho "menu 5 builds it again on the next PHP version change, or on a run with no imap.ini; set PHPIMAP='n' in /etc/centminmod/custom_config.inc if imap is not needed" $boldyellow
  fi
}

# the libc-client headers (uw-imap-devel) imap builds with: --with-imap for PHP 8.3 and older
# (inc/php_configure.inc) and PECL imap for 8.4+. A PHP slot build adds only uw-imap-devel at the
# installed libc-client's version (php_ext_devel_pkg), so the library the primary PHP links is
# never upgraded
phpimap_devel_install() {
  local pkg repoopt=''
  if [[ -z "${CMM_PHP_SLOT:-}" ]]; then
    phpimap_install
    return
  fi
  [[ "$PHPIMAP" = [yY] ]] || return 0
  rpm -q uw-imap-devel >/dev/null 2>&1 && return 0
  pkg=$(php_ext_devel_pkg uw-imap-devel libc-client) || return 1
  [[ "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]] && repoopt='--enablerepo=remi'
  yum${CACHESKIP} -y install "$pkg" $repoopt
  rpm -q uw-imap-devel >/dev/null 2>&1
}

phpimap_pecl_install() {
  local php_config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" php_bin="${CMM_PHP_PREFIX:-/usr/local}/bin/php"
  local vernum ver src_dir src_file src_url ext_dir ini="${CONFIGSCANDIR}/imap.ini"
  [[ "$PHP_INSTALL" = [yY] && "$PHPIMAP" = [yY] ]] || return 0
  vernum=$("$php_config" --vernum 2>/dev/null)
  [[ "$vernum" =~ ^[0-9]+$ ]] || { phpimap_pecl_fail "could not read the PHP version from $php_config"; return; }
  ver=$("$php_config" --version 2>/dev/null)
  if (( vernum < 80400 )); then
    # PHP 8.3 and older build imap in: the imap.ini written for PHP 8.4+ would load it twice
    if phpimap_ini_ours; then
      echo "PHP $ver builds imap in: removing $ini"
      rm -f "$ini"
    fi
    return 0
  fi
  # the PHP manual advises against imap on a thread-safe (ZTS) PHP (PHP_EXTRAOPTS --enable-zts);
  # our imap.ini from a non-ZTS build names an imap.so this PHP does not have
  if phpimap_zts; then
    echo "PHP $ver is a thread-safe (ZTS) build: PECL imap is not built, imap is not thread-safe"
    if phpimap_ini_ours; then
      echo "removing $ini"
      rm -f "$ini"
    fi
    return 0
  fi
  # one build per PHP per run: menu 5 can reach this from more than one place
  [[ "${PHPIMAP_PECL_BUILT:-}" != "$php_config $vernum" ]] || return 0
  PHPIMAP_PECL_BUILT="$php_config $vernum"
  echo "*************************************************"
  cecho "* Installing PECL imap PHP extension for PHP $ver" $boldgreen
  echo "*************************************************"
  phpimap_devel_install || { phpimap_pecl_fail "uw-imap-devel is not installed (see above)"; return; }
  check_devtoolset_php
  enable_devtoolset "$CLANG_PHP" || { phpimap_pecl_fail "the compiler setup failed"; return; }
  if (( vernum >= 80600 )); then
    src_dir="pecl-mail-imap-${PHPIMAP_PECL_EIGHTSIX_COMMIT}"
    src_file="${src_dir}.tar.gz"
    src_url="https://github.com/php/pecl-mail-imap/archive/${PHPIMAP_PECL_EIGHTSIX_COMMIT}.tar.gz"
  else
    src_dir="imap-${PHPIMAP_PECL_VER}"
    src_file="${src_dir}.tgz"
    src_url="https://pecl.php.net/get/${src_file}"
  fi
  # a subshell: its cd stays there, and a failed step ends only the build
  if ! (
    cd "$DIR_TMP" || exit 1
    if ! tar -tzf "$src_file" >/dev/null 2>&1; then
      rm -f "$src_file"
      echo "wget ${WGETOPT} -O $src_file $src_url --tries=3 --timeout=60"
      wget ${WGETOPT} -O "$src_file" "$src_url" --tries=3 --timeout=60 || exit 1
    fi
    rm -rf "$src_dir"
    # an archive without the expected source tree is dropped, so the next run downloads it again
    tar xzf "$src_file" && cd "$src_dir" && [[ -f config.m4 ]] || { rm -f "$DIR_TMP/$src_file"; exit 1; }
    "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || exit 1
    # the c-client packages are built with Kerberos and SSL support, so both are required;
    # phpize looks for libc-client under lib unless --with-libdir names lib64
    # installer*.sh leave OPENSSL_LIBS="-L /usr/lib64 ..." set for the first install: PHP's
    # configure reads that lone -L as an empty path, which then swallows -lc-client
    OPENSSL_LIBS="${OPENSSL_LIBS//-L \//-L/}" CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="$php_config" --with-libdir="${LIBDIR:-lib64}" --with-imap${PHP_IMAP_CUSTOM_PATH:+=$PHP_IMAP_CUSTOM_PATH} --with-kerberos --with-imap-ssl || exit 1
    make${MAKETHREADS} || exit 1
    make install
  ); then
    phpimap_pecl_fail "the build of $src_url failed (see above)"
    return
  fi
  ext_dir=$(php_extension_dir)
  [[ -n "$ext_dir" && -s "$ext_dir/imap.so" ]] || { phpimap_pecl_fail "imap.so is not in the PHP extension dir '${ext_dir}'"; return; }
  if [[ -e "$ini" ]] && ! phpimap_ini_ours; then
    echo "keeping the hand-made $ini (it does not carry the Centmin Mod marker line)"
  elif [[ ! -e "$ini" && -z "${CMM_PHP_SLOT:-}" ]] && phpimap_loads 2>/dev/null; then
    # a second extension=imap.so would make PHP warn that imap is already loaded
    echo "imap already loads from another ini in ${CONFIGSCANDIR} or php.ini: no $ini written"
  else
    # written beside it and renamed, so a failed write never leaves a truncated imap.ini without the marker
    { printf '%s\n' "$PHPIMAP_INI_MARKER" 'extension=imap.so' > "$ini.cmmtmp" && mv -f "$ini.cmmtmp" "$ini"; } ||
      { rm -f "$ini.cmmtmp"; phpimap_pecl_fail "could not write $ini"; return; }
  fi
  if ! phpimap_loads; then
    phpimap_pecl_fail "imap.so was built but PHP $ver does not load it (see any PHP warning above)"
    return
  fi
  env -u PHPRC -u PHP_INI_SCAN_DIR "$php_bin" --ri imap
  echo "*************************************************"
  cecho "* PECL imap PHP extension installed for PHP $ver" $boldgreen
  echo "*************************************************"
}
