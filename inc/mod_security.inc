modsecurity_install() {
  local newowaspver=n crs_new crs_old crs_ok crs_f crs_setup modsec_mainconf_ok modsec_yajl_opt=''
  if [[ "$NGINX_MODSECURITY" = [yY] && "$DYNAMIC_SUPPORT" = [yY] ]]; then
    MODSEC_INSTALLED=y
    # DEVTOOLSETSEVEN='y'
    NGINX_DEVTOOLSETGCC='y'
    CLANG='n'
    # https://www.nginx.com/blog/compiling-and-installing-modsecurity-for-open-source-nginx/
    # build libmodsecurity
    echo
    echo "build libmodsecurity..."
    # https://github.com/owasp-modsecurity/ModSecurity/wiki/Compilation-recipes

    # force devtoolset gcc usage
    if [[ "$CENTOS_SIX" -eq 6 || "$CENTOS_SEVEN" -eq 7 ]]; then
      if [[ ! -f /opt/rh/devtoolset-11/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/devtoolset-11/root/usr/bin/gcc && -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-10/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/devtoolset-10/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/devtoolset-10/root/usr/bin/gcc && -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-10/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-9/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-8/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-7/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      fi
    fi
    if [[ "$CENTOS_EIGHT" -eq 8 || "$CENTOS_NINE" -eq 9 || "$CENTOS_TEN" -eq 10 ]]; then
      if [[ "$GCC_TOOLSET_VER" = 16 && "$DEVTOOLSETFIFTTEEN" = [yY] ]]; then
        # GCC Toolset 16 opt-in: activate it directly so the older-toolset checks below
        # can't replace its compiler or drop its C++ standard flag
        enable_gcc_toolset15 || return 1
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++${GCC_TOOLSET_CXXSTD}"
        else
          export CC="gcc"
          export CXX="g++${GCC_TOOLSET_CXXSTD}"
        fi
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
        enable_gcc_toolset15 || return 1
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++${GCC_TOOLSET_CXXSTD}"
        else
          export CC="gcc"
          export CXX="g++${GCC_TOOLSET_CXXSTD}"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-14/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-13/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-12/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-11/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-10/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ ! -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
        scl_install
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      elif [[ -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-9/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
          export CC="ccache gcc"
          export CXX="ccache g++"
        else
          export CC="gcc"
          export CXX="g++"
        fi
        # export CFLAGS="-Wimplicit-fallthrough=0"
        gcc --version
        g++ --version
      fi
    fi
   
    if [[ "$CENTOS_TEN" -eq 10 ]]; then
      # EL10 has no yajl packages, build yajl into /usr/local/nginx-dep
      modsec_yajl_install && modsec_yajl_opt=' --with-yajl=/usr/local/nginx-dep'
    else
      if [[ ! -f /usr/bin/json_verify && ! -f /usr/include/yajl/yajl_common.h ]]; then
        yum -y install yajl yajl-devel
      fi
      if [ ! -f /usr/bin/json_verify ]; then
        yum -y install yajl
      fi
      if [ ! -f /usr/include/yajl/yajl_common.h ]; then
        yum -y install yajl-devel
      fi
    fi
    if [ ! -f /usr/bin/ssdeep ]; then
      yum -y install ssdeep ssdeep-devel
    fi
    if [ ! -f /usr/include/lmdb.h ]; then
      yum -y install lmdb lmdb-devel
    fi
    pushd "$DIR_TMP"

    # install libmaxminddb when missing or older than 1.4.2
    if [ ! -f /usr/local/nginx-dep/bin/mmdblookup ] || [[ "$(/usr/local/nginx-dep/bin/mmdblookup --version 2>/dev/null | awk '/version/ {split($3, v, "."); printf "%d%03d%03d", v[1], v[2], v[3]}')" -lt '1004002' ]]; then
      install_libmaxmindb
    fi
    
    rm -rf ModSecurity
    # pinned release tag instead of the unreleased v3/master branch
    git clone --depth 1 -b "v${MODSECURITY_LIBVER}" --single-branch https://github.com/owasp-modsecurity/ModSecurity
    cd ModSecurity
    git submodule init
    # others/mbedtls carries nested submodules libmodsecurity configure needs
    git submodule update --init --recursive
    ./build.sh
    if [[ -f /usr/local/nginx-dep/lib/libmaxminddb.so && "$NGINX_MODSECURITY_MAXMIND" = [yY] ]]; then
      export PKG_CONFIG_PATH=/usr/lib64/pkgconfig:/usr/share/pkgconfig:/usr/local/nginx-dep/lib/pkgconfig
      ./configure --prefix=/usr/local/nginx-dep${modsec_yajl_opt}
      # ./configure --prefix=/usr/local/nginx-dep --with-maxmind=/usr/local/nginx-dep
    elif [[ -f /usr/local/nginx-dep/lib/libmaxminddb.so && "$NGINX_MODSECURITY_MAXMIND" = [nN] ]]; then
      export PKG_CONFIG_PATH=/usr/lib64/pkgconfig:/usr/share/pkgconfig:/usr/local/nginx-dep/lib/pkgconfig
      ./configure --prefix=/usr/local/nginx-dep --without-maxmind${modsec_yajl_opt}
    else
      export PKG_CONFIG_PATH=/usr/lib64/pkgconfig:/usr/share/pkgconfig:/usr/local/nginx-dep/lib/pkgconfig
      ./configure --prefix=/usr/local/nginx-dep${modsec_yajl_opt}
    fi
    make${MAKETHREADS}
    make install
    popd

    if [[ -f /usr/local/nginx-dep/lib/libmodsecurity.so ]] && [[ "$NGINX_MODSECURITY" = [yY] && "$DYNAMIC_SUPPORT" = [yY] ]]; then
        # MODSEC_VER=$(strings /usr/local/nginx-dep/lib/libmodsecurity.so | awk '/Apache\// {print $3}' | awk -F "/" '{print $2}')
        echo
        echo "setup MODSEC_OPT"
        pushd "$DIR_TMP"
        rm -rf ModSecurity-nginx
        # v1.0.5+ runs in the ACCESS phase, after limit_req/limit_conn; v1.0.4
        # and older hooked the REWRITE/PREACCESS phases
        git clone --depth 1 -b "v${MODSECURITY_NGINXVER}" https://github.com/owasp-modsecurity/ModSecurity-nginx.git
        ls -lah "${DIR_TMP}/ModSecurity-nginx"
        if [ -d "${DIR_TMP}/ModSecurity-nginx" ]; then
          MODSEC_OPT=" --add-dynamic-module=../ModSecurity-nginx"
          if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
            echo "load_module \"modules/ngx_http_modsecurity_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
          fi
        else
          MODSEC_OPT=""
        fi
        popd
    else
        MODSEC_OPT=""
    fi
    echo "MODSEC_OPT = $MODSEC_OPT"
  
    if [ ! -f /usr/local/nginx/modsec/modsecurity.conf ]; then
      mkdir -p /usr/local/nginx/modsec
      wget -P /usr/local/nginx/modsec/ "https://github.com/owasp-modsecurity/ModSecurity/raw/v${MODSECURITY_LIBVER}/modsecurity.conf-recommended"
      wget -P /usr/local/nginx/modsec/ "https://github.com/owasp-modsecurity/ModSecurity/raw/v${MODSECURITY_LIBVER}/unicode.mapping"
      mv /usr/local/nginx/modsec/modsecurity.conf-recommended /usr/local/nginx/modsec/modsecurity.conf
      if [[ "$NGINX_MODSECURITY_JSONLOGS" = [yY] ]]; then
        # switch to ModSecurity JSON formatted logs
        if [ ! "$(grep 'SecAuditLogFormat JSON' /usr/local/nginx/modsec/modsecurity.conf)" ]; then
          sed -i 's|^SecRuleEngine DetectionOnly|SecRuleEngine On\nSecAuditLogFormat JSON|' /usr/local/nginx/modsec/modsecurity.conf
          sed -i 's|^SecRuleEngine On|SecRuleEngine On\nSecAuditLogFormat JSON|' /usr/local/nginx/modsec/modsecurity.conf
        fi
      fi
      # if [[ "$NGINX_MODSECURITY_DETECTONLY" = [nN] ]]; then
      #   sed -i 's/SecRuleEngine DetectionOnly/SecRuleEngine On/' /usr/local/nginx/modsec/modsecurity.conf
      # elif [[ "$NGINX_MODSECURITY_DETECTONLY" = [yY] ]]; then
      #   sed -i 's/SecRuleEngine On/SecRuleEngine DetectionOnly/' /usr/local/nginx/modsec/modsecurity.conf
      # fi
    fi
    # the CRS version main.conf uses now: its crs-setup.conf Include, quoted or indented or not
    crs_old=$(sed -n 's|^[[:space:]]*Include[[:space:]]\{1,\}"\{0,1\}\(/usr/local/nginx/coreruleset-[^/"]*\)/crs-setup\.conf"\{0,1\}[[:space:]]*$|\1|p' /usr/local/nginx/modsec/main.conf 2>/dev/null | head -n1)
    crs_new="/usr/local/nginx/coreruleset-${MODSECURITY_OWASPVER}"
    if [ ! -f "$crs_new/crs-setup.conf" ]; then
      pushd "$DIR_TMP"
      rm -rf "coreruleset-${MODSECURITY_OWASPVER}"
      # a failed download keeps the existing main.conf and its CRS version; a copy without
      # crs-setup.conf, left by an earlier failed run, is moved aside so the mv can replace it
      if wget -4 -O "v${MODSECURITY_OWASPVER}.tar.gz" "https://github.com/coreruleset/coreruleset/archive/v${MODSECURITY_OWASPVER}.tar.gz" && tar xvzf "v${MODSECURITY_OWASPVER}.tar.gz" && [ -f "coreruleset-${MODSECURITY_OWASPVER}/crs-setup.conf.example" ] && { [[ ! -e "$crs_new" && ! -L "$crs_new" ]] || mv "$crs_new" "${crs_new}.incomplete-${DT}"; } && mv "coreruleset-${MODSECURITY_OWASPVER}" /usr/local/nginx; then
        echo
        ls -lah "$crs_new"
        echo
        # carry the rule exclusions of the CRS version main.conf uses now into the new one
        crs_ok=y
        for crs_f in REQUEST-900-EXCLUSION-RULES-BEFORE-CRS RESPONSE-999-EXCLUSION-RULES-AFTER-CRS; do
          if [[ -n "$crs_old" && "$crs_old" != "$crs_new" && -f "$crs_old/rules/${crs_f}.conf" ]]; then
            echo "keeping ${crs_f}.conf from $crs_old"
            cp "$crs_old/rules/${crs_f}.conf" "$crs_new/rules/${crs_f}.conf" || crs_ok=n
          else
            cp "$crs_new/rules/${crs_f}.conf.example" "$crs_new/rules/${crs_f}.conf" || crs_ok=n
          fi
        done
        # crs-setup.conf last: it marks a complete copy, the one main.conf may point at
        if [[ "$crs_ok" = y ]] && cp "$crs_new/crs-setup.conf.example" "$crs_new/crs-setup.conf"; then
          newowaspver='y'
        else
          rm -f "$crs_new/crs-setup.conf"
          cecho "OWASP CRS ${MODSECURITY_OWASPVER} setup failed, keeping the existing rules" $boldyellow
        fi
        echo
        ls -lah "$crs_new/rules/"
        echo
      else
        cecho "OWASP CRS ${MODSECURITY_OWASPVER} download or install failed, keeping the existing rules" $boldyellow
      fi
      popd
    fi
    # never point main.conf at a CRS version that is not installed; (re)write it for a new
    # download, or when it still uses another CRS version installed here
    crs_setup="$crs_new/crs-setup.conf"
    if [[ -f "$crs_setup" ]] && { [[ ! -f /usr/local/nginx/modsec/main.conf || "$newowaspver" = [yY] ]] || [[ -n "$crs_old" && "$crs_old" != "$crs_new" ]]; }; then
      modsec_mainconf_ok=y
      if [ -f /usr/local/nginx/modsec/main.conf ]; then
        MODSEC_DT=$(date +"%d%m%y-%H%M%S")
        # backup existing /usr/local/nginx/modsec/main.conf if it exists
        if cp -a /usr/local/nginx/modsec/main.conf "/usr/local/nginx/modsec/main.conf-backup-${MODSEC_DT}"; then
          echo
          echo "detected existing /usr/local/nginx/modsec/main.conf file"
          echo "backed up to /usr/local/nginx/modsec/main.conf-backup-${MODSEC_DT}"
          echo
        else
          modsec_mainconf_ok=n
          cecho "could not back up /usr/local/nginx/modsec/main.conf, leaving it unchanged" $boldyellow
        fi
      fi
      # write a temporary file first, so a failed write never leaves main.conf empty
      if [[ "$modsec_mainconf_ok" = y ]]; then
        if [[ -f /usr/local/nginx/modsec/main.conf && "$newowaspver" != [yY] ]]; then
          # it uses another CRS version installed here: switch only its two CRS Include lines,
          # so the site's own lines stay
          sed -e "s|^\([[:space:]]*Include[[:space:]]\{1,\}\"\{0,1\}\)${crs_old}/crs-setup\.conf|\1${crs_new}/crs-setup.conf|" \
              -e "s|^\([[:space:]]*Include[[:space:]]\{1,\}\"\{0,1\}\)${crs_old}/rules/\*\.conf|\1${crs_new}/rules/*.conf|" \
              /usr/local/nginx/modsec/main.conf > /usr/local/nginx/modsec/main.conf.new
        else
          cat > "/usr/local/nginx/modsec/main.conf.new" <<EOF
# Edit to set SecRuleEngine On
Include "/usr/local/nginx/modsec/modsecurity.conf"

# OWASP CRS rules
Include /usr/local/nginx/coreruleset-${MODSECURITY_OWASPVER}/crs-setup.conf
Include /usr/local/nginx/coreruleset-${MODSECURITY_OWASPVER}/rules/*.conf

# Basic test rule
SecRule ARGS:testparam "@contains test" "id:1234,deny,status:403"
EOF
        fi && mv -f /usr/local/nginx/modsec/main.conf.new /usr/local/nginx/modsec/main.conf || modsec_mainconf_ok=n
      fi
      if [[ "$modsec_mainconf_ok" = y ]]; then
        echo "    modsecurity on;
      modsecurity_rules_file /usr/local/nginx/modsec/main.conf;" > "${CENTMINLOGDIR}/modsecurity_rules_file_syntax_${DT}.log"
        # curl -I localhost?testparam=test
      else
        rm -f /usr/local/nginx/modsec/main.conf.new
      fi
    fi
  
    modsec_virtualconf
  if [[ "$NGINX_MODSECURITY" = [yY] ]]; then
cat > /etc/logrotate.d/modsecurity <<EOF
/var/log/modsec_audit.log
{
  daily
  dateext
  missingok
  rotate 10
  maxsize 500M
  missingok
  compress
  delaycompress
  notifempty
}
EOF
  fi
  MODSEC_INSTALLED=y
  # DEVTOOLSETSEVEN='y'
  NGINX_DEVTOOLSETGCC='y'
  CLANG='n'
  export CLANG='n'
  echo "ModSecurity Check for CLANG = $CLANG"
  elif [ -f /usr/local/nginx/conf/conf.d/virtual.conf ]; then
    # initial installs run this before virtual.conf is copied; the shipped template has no
    # modsecurity lines to comment out
    MODSEC_INCLUDECHECK=$(grep '/usr/local/nginx/modsec/main.conf' /usr/local/nginx/conf/conf.d/virtual.conf)
    if [[ "$NGINX_MODSECURITY" != [yY] && "$MODSEC_INCLUDECHECK" ]]; then
      sed -i 's|^    modsecurity on;|    #modsecurity on;|g' /usr/local/nginx/conf/conf.d/virtual.conf
      sed -i 's|^    modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;|    #modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;|g' /usr/local/nginx/conf/conf.d/virtual.conf
    fi
  fi
}

modsec_yajl_install() {
  # libmodsecurity 3.0.18+ built without YAJL sets REQBODY_ERROR for every JSON request
  # body, so rule 200002 rejects it with SecRuleEngine On. Build yajl 2.1.0, the last
  # upstream release, with patches/yajl/ (CVE-2017-16516, CVE-2022-24795,
  # CVE-2023-33460, CMake 4) into /usr/local/nginx-dep
  local yajl_ver='2.1.0'
  local yajl_sha256='3fb73364a5a30efe615046d07e6db9d09fd2b41c763c5f7d3bfb121cd5c5ac5a'
  local yajl_tgz="yajl-${yajl_ver}.tar.gz"
  local yajl_patch yajl_ok=y
  pushd "$DIR_TMP" >/dev/null || return 1
  # reuse a downloaded tarball only when its sha256 matches
  if ! echo "${yajl_sha256}  ${yajl_tgz}" | sha256sum -c --status - 2>/dev/null; then
    rm -f "$yajl_tgz"
    wget -4 -O "$yajl_tgz" "https://github.com/lloyd/yajl/archive/refs/tags/${yajl_ver}.tar.gz"
  fi
  if ! echo "${yajl_sha256}  ${yajl_tgz}" | sha256sum -c --status - 2>/dev/null; then
    rm -f "$yajl_tgz"
    yajl_ok=n
  else
    rm -rf "yajl-${yajl_ver}"
    if tar xzf "$yajl_tgz" && cd "yajl-${yajl_ver}"; then
      for yajl_patch in "${CUR_DIR}/patches/yajl/yajl-${yajl_ver}-"*.patch; do
        patch -p1 < "$yajl_patch" || { yajl_ok=n; break; }
      done
      if [[ "$yajl_ok" = y ]]; then
        mkdir build && cd build &&
        cmake -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_FLAGS="-fstack-protector-strong -D_FORTIFY_SOURCE=2" \
        -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,relro,-z,now" \
        -DCMAKE_INSTALL_PREFIX=/usr/local/nginx-dep \
        -DCMAKE_INSTALL_RPATH=/usr/local/nginx-dep/lib \
        .. && make${MAKETHREADS} && make install || yajl_ok=n
      fi
    else
      yajl_ok=n
    fi
  fi
  popd >/dev/null
  if [[ "$yajl_ok" = y && -f /usr/local/nginx-dep/include/yajl/yajl_parse.h && -f /usr/local/nginx-dep/lib/libyajl.so ]]; then
    return 0
  fi
  cecho "yajl ${yajl_ver} download, checksum or build failed: libmodsecurity is built without JSON support and rejects JSON request bodies with SecRuleEngine On" $boldyellow
  return 1
}

modsec_virtualconf() {
  # enable or disable the modsecurity directives in the default vhost. ngxinstallmain
  # calls this again after copying the nginx config templates, because on an initial
  # install virtual.conf does not exist yet when modsecurity_install runs
  if [ ! -f /usr/local/nginx/conf/conf.d/virtual.conf ]; then
    return 0
  fi
  MODSEC_INCLUDECHECK=$(grep '/usr/local/nginx/modsec/main.conf' /usr/local/nginx/conf/conf.d/virtual.conf)

  # only enable the modsecurity directives when the connector module is being built,
  # a failed libmodsecurity build would otherwise leave nginx -t failing
  if [[ "$NGINX_MODSECURITY" = [yY] && -z "$MODSEC_OPT" ]]; then
    echo "libmodsecurity or ModSecurity-nginx not available, modsecurity directives left disabled"
  fi
  if [[ "$NGINX_MODSECURITY" = [yY] && -n "$MODSEC_OPT" && -z "$MODSEC_INCLUDECHECK" && -f /usr/local/nginx/modsec/main.conf ]]; then
    sed -i 's/# ssi  on;/# ssi  on; \n\n    modsecurity on;\n    modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;/g' /usr/local/nginx/conf/conf.d/virtual.conf
  elif [[ "$NGINX_MODSECURITY" = [yY] && -n "$MODSEC_OPT" && "$MODSEC_INCLUDECHECK" && -f /usr/local/nginx/modsec/main.conf ]]; then
    sed -i 's|^    #modsecurity on;|    modsecurity on;|g' /usr/local/nginx/conf/conf.d/virtual.conf
    sed -i 's|^    #modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;|    modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;|g' /usr/local/nginx/conf/conf.d/virtual.conf
  else
    sed -i 's|^    modsecurity on;|    #modsecurity on;|g' /usr/local/nginx/conf/conf.d/virtual.conf
    sed -i 's|^    modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;|    #modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;|g' /usr/local/nginx/conf/conf.d/virtual.conf
  fi
  if [[ "$NGINX_MODSECURITY" != [yY] && "$MODSEC_INCLUDECHECK" ]]; then
    sed -i 's|^    modsecurity on;|    #modsecurity on;|g' /usr/local/nginx/conf/conf.d/virtual.conf
    sed -i 's|^    modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;|    #modsecurity_rules_file \/usr\/local\/nginx\/modsec\/main.conf;|g' /usr/local/nginx/conf/conf.d/virtual.conf
  fi
}
