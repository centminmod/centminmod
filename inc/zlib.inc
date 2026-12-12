# Select before dependency pipelines so subsequent builds inherit the same compiler.
nginx_dependency_compiler() {
    NGX_DEP_GCC15=n
    if [[ "$DEVTOOLSETFIFTTEEN" = [yY] && "$NGINX_DEVTOOLSETGCC" = [yY] && "$CLANG" != [yY] ]] && [[ "$CENTOS_EIGHT" = 8 || "$CENTOS_NINE" = 9 || "$CENTOS_TEN" = 10 ]]; then
        enable_gcc_toolset15 || return 1
        NGX_DEP_GCC15=y
        if [[ " $CFLAGS " != *' -std='* ]]; then
            export CFLAGS="${CFLAGS} -std=gnu17"
        fi
        # GCC 15 uses BFD in the Nginx build; an explicit mold request takes priority.
        local linker=' -fuse-ld=bfd'
        if [[ "$NGX_LDMOLD" = [yY] ]]; then
            if [[ -x /usr/bin/mold ]]; then
                linker=' -fuse-ld=mold'
            elif [[ -x /usr/local/libexec/mold/ld ]]; then
                linker=' -B/usr/local/libexec/mold'
            else
                echo 'ERROR: Requested Nginx mold linker is unavailable.' >&2
                return 1
            fi
        fi
        if [[ " $LDFLAGS " != *"$linker "* ]]; then
            export LDFLAGS="${LDFLAGS}${linker}"
        fi
        # Activation alone does not prove that the selected compiler can link.
        $CC $CFLAGS $LDFLAGS -x c -o /dev/null - <<<'int main(void) { return 0; }' || return 1
        $CXX $CXXFLAGS $LDFLAGS -x c++ -o /dev/null - <<<'int main() { return 0; }' || return 1
    fi
}

zlib_ccache() {
    local CC="$CC" CXX="$CXX"
    if [[ -d "${DIR_TMP}/ccache-${CCACHE_VER}/" ]]; then
        export CC="gcc"
        export CXX="g++"
        pushd "${DIR_TMP}/ccache-${CCACHE_VER}/"
        make clean
        ./configure
        make${MAKETHREADS}
        make install
        popd
    fi
}

zlibsymlink_fix() {
    if [[ "$CLOUDFLARE_ZLIB" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' ]]; then
        echo
        # fix symlink
        rm -rf /usr/local/lib/libz.so
        rm -rf /usr/local/lib/libz.so.1
        pushd /usr/local/lib/
        ln -s "libz.so.${CLOUDFLARE_ZLIBVER}" libz.so
        ln -s "libz.so.${CLOUDFLARE_ZLIBVER}" libz.so.1
        popd
        echo
        echo "lsof | grep nginx | grep -E -v 'php-fpm|scheduler' | grep libz"
        lsof | grep nginx | grep -E -v 'php-fpm|scheduler' | grep libz
        echo
        echo "ls -lahrt /usr/local/lib | grep libz"
        ls -lahrt /usr/local/lib | grep libz
        echo
        echo "ls -lahrt /usr/local/include | grep z"
        ls -lahrt /usr/local/include | grep z
        echo
    else
        # fix symlink
        rm -rf /usr/local/lib/libz.so
        rm -rf /usr/local/lib/libz.so.1
        pushd /usr/local/lib/
        ln -s "libz.so.${NGINX_ZLIBVER}" libz.so
        ln -s "libz.so.${NGINX_ZLIBVER}" libz.so.1
        popd
    fi
}

zlibng_install() {
  nginx_dependency_compiler || return 1
  if [[ "$NGINX_ZLIBNG" = [yY] ]]; then
    CLOUDFLARE_ZLIB='n'
    NGINX_ZLIBCUSTOM='n'

    if [[ "$NGX_DEP_GCC15" != y && "$CLANG" != [yY] ]]; then
    if [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
        source /opt/gcc8/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache gcc"
            export CXX="ccache g++"
        else
            export CC="gcc"
            export CXX="g++"
        fi
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
        source /opt/gcc9/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache gcc"
            export CXX="ccache g++"
        else
            export CC="gcc"
            export CXX="g++"
        fi
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/devtoolset-10/root/usr/bin/gcc && -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    fi

    echo
    echo "install zlib-ng..."
    echo
    pushd "$DIR_TMP"
    if [ -d zlib-ng ]; then
      rm -rf zlib-ng
    fi
    time git clone https://github.com/zlib-ng/zlib-ng || return 1
    cd zlib-ng
    CFLAGS="$CFLAGS -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="$CXXFLAGS -fPIC -O2" LDFLAGS="$LDFLAGS -Wl,-z,relro,-z,now -pie" ./configure --zlib-compat --prefix=/usr/local/zlib-ng || return 1
    make${MAKETHREADS} || return 1
    make -d install || return 1
    zlibng_check=$?
    if [[ "$(uname -m)" = 'x86_64' ]]; then
        ln -sf /usr/local/zlib-ng/lib /usr/local/zlib-ng/lib64
    fi
    popd
    echo
    echo "zlib-ng installed"
    echo
  fi
}

install_cfzlib() {
    local CFLAGS="$CFLAGS" CXXFLAGS="$CXXFLAGS"
    nginx_dependency_compiler || return 1
    if [[ "$CLOUDFLARE_ZLIB" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' ]]; then
        if [[ "$NGX_DEP_GCC15" != y && "$CLANG" != [yY] ]]; then
        # disable clang compiler and switch to gcc compiler due to clang 3.4.2 errors when enabling
        # cloudflare zlib
        if [[ "$CLANG" = [yY] && "$CENTOS_SEVEN" -eq '7' ]]; then
            CLANG='y'
            CLANG_FOUR='y'
        elif [[ "$CLANG" = [yY] && "$CENTOS_SIX" -eq '6' ]]; then
            CLANG='n'
            DEVTOOLSETSEVEN='n'
            DEVTOOLSETEIGHT='y'
        elif [[ "$DEVTOOLSETFIFTTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_TEN" -eq '10' ]]; then
            CLANG='n'
            DEVTOOLSETFIFTTEEN='y'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETFOURTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_TEN" -eq '10' ]]; then
            CLANG='n'
            DEVTOOLSETFIFTTEEN='n'
            DEVTOOLSETFOURTEEN='y'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETFIFTTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_NINE" -eq '9' ]]; then
            CLANG='n'
            DEVTOOLSETFIFTTEEN='y'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETFIFTTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_EIGHT" -eq '8' ]]; then
            CLANG='n'
            DEVTOOLSETFIFTTEEN='y'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETFIFTTEEN" != [yY] && "$DEVTOOLSETFOURTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_NINE" -eq '9' ]]; then
            CLANG='n'
            DEVTOOLSETFIFTTEEN='n'
            DEVTOOLSETFOURTEEN='y'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETFIFTTEEN" != [yY] && "$DEVTOOLSETFOURTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_EIGHT" -eq '8' ]]; then
            CLANG='n'
            DEVTOOLSETFIFTTEEN='n'
            DEVTOOLSETFOURTEEN='y'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETFOURTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_NINE" -eq '9' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='y'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETFOURTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_EIGHT" -eq '8' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='y'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETTHIRTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_NINE" -eq '9' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='y'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETTHIRTEEN" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_EIGHT" -eq '8' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='y'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETTWELVE" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_NINE" -eq '9' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='y'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETTWELVE" = [yY] && "$CLANG" = [nN] ]] && [[ "$CENTOS_EIGHT" -eq '8' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='y'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETELEVEN" = [yY] && "$CLANG" = [nN] && "$CENTOS_NINE" -eq '9' ]]; then
            CLANG='n'
            # DEVTOOLSETELEVEN='y'
            # DEVTOOLSETTEN='n'
            # DEVTOOLSETNINE='n'
            # DEVTOOLSETEIGHT='n'
            # DEVTOOLSETSEVEN='n'
            unset CC
            unset CXX
            if [[ "$INITIALINSTALL" != [yY] ]]; then
                export CC="ccache gcc"
                export CXX="ccache g++"
            else
                export CC="gcc"
                export CXX="g++"
            fi
            gcc --version
            g++ --version
        elif [[ "$DEVTOOLSETELEVEN" = [yY] && "$CLANG" = [nN] && "$CENTOS_EIGHT" -eq '8' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='y'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETELEVEN" = [yY] && "$CLANG" = [nN] && "$CENTOS_SEVEN" -eq '7' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='y'
            DEVTOOLSETTEN='n'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETTEN" = [yY] && "$CLANG" = [nN] && "$CENTOS_NINE" -eq '9' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='y'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETTEN" = [yY] && "$CLANG" = [nN] && "$CENTOS_EIGHT" -eq '8' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='y'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        elif [[ "$DEVTOOLSETTEN" = [yY] && "$CLANG" = [nN] && "$CENTOS_SEVEN" -eq '7' ]]; then
            CLANG='n'
            DEVTOOLSETFOURTEEN='n'
            DEVTOOLSETTHIRTEEN='n'
            DEVTOOLSETTWELVE='n'
            DEVTOOLSETELEVEN='n'
            DEVTOOLSETTEN='y'
            DEVTOOLSETNINE='n'
            DEVTOOLSETEIGHT='n'
            DEVTOOLSETSEVEN='n'
        else
            CLANG='n'
            DEVTOOLSETSEVEN='n'
            DEVTOOLSETEIGHT='y'
        fi

    if [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
        source /opt/gcc8/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache gcc"
            export CXX="ccache g++"
        else
            export CC="gcc"
            export CXX="g++"
        fi
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
        source /opt/gcc9/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache gcc"
            export CXX="ccache g++"
        else
            export CC="gcc"
            export CXX="g++"
        fi
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/devtoolset-10/root/usr/bin/gcc && -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/devtoolset-11/root/usr/bin/gcc && -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
        source /opt/rh/devtoolset-11/enable
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache gcc"
            export CXX="ccache g++"
        else
            export CC="gcc"
            export CXX="g++"
        fi
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
        ZLIB_DEVTOOLSET_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        ZLIB_DEVTOOLSET_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETTHIRTEEN" = [yY] && -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-13/root/usr/libexec/gcc/x86_64-redhat-linux/13/ld.gold'
        ZLIB_DEVTOOLSET_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        ZLIB_DEVTOOLSET_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
        gcc --version
        g++ --version
    fi

    if [[ "$DEVTOOLSETFOURTEEN" = [yY] && -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc && -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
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
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-14/root/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
        ZLIB_DEVTOOLSET_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        ZLIB_DEVTOOLSET_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
        gcc --version
        g++ --version
    fi

        # ld.gold corrections for GCC 14 changes
        if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGX_LDGOLD" = [yY] ]] && [[ "$DEVTOOLSETTWELVE" = [yY] || "$DEVTOOLSETTHIRTEEN" = [yY] || "$DEVTOOLSETFOURTEEN" = [yY] ]]; then
          NGX_LDGOLD_GCCPATH="$LD_GOLD_GCCPATH"
        elif [[ "$NGX_LDGOLD" = [yY] && "$CENTOS_SIX" -ne '6' ]]; then
          # CentOS 6 without devtoolset builds cloudflare zlib with system GCC 4.4.7 which has no -fuse-ld option
          NGX_LDGOLD_GCCPATH=" -fuse-ld=gold"
        fi
        # if only 1 cpu thread use -O2 to keep compile times sane
        if [[ "$CPUS" = '1' ]]; then
           export CFLAGS="-O2${ZLIB_DEVTOOLSET_FALLTHROUGH}${ZLIB_DEVTOOLSET_EXTRAFLAGS} -pipe${NGX_LDGOLD_GCCPATH}"
        else
           export CFLAGS="-O3${ZLIB_DEVTOOLSET_FALLTHROUGH}${ZLIB_DEVTOOLSET_EXTRAFLAGS} -pipe${NGX_LDGOLD_GCCPATH}"
        fi
        export CXXFLAGS="$CFLAGS"

        fi
        if [[ "$NGX_DEP_GCC15" = y ]]; then
            if [[ "$CPUS" = 1 ]]; then
                export CFLAGS="-O2 $CFLAGS -pipe -Wimplicit-fallthrough=0"
            else
                export CFLAGS="-O3 $CFLAGS -pipe -Wimplicit-fallthrough=0"
            fi
        fi

        install_cfzlibstartdir=$(pwd)
        echo
        echo "install zlib cloudflare..."
        echo
        echo "pwd"
        pwd
        pushd "$DIR_TMP"
        rm -rf "zlib-cloudflare-${CLOUDFLARE_ZLIBVER}"
        if [ ! -d "zlib-cloudflare-${CLOUDFLARE_ZLIBVER}" ]; then
            git clone https://github.com/cloudflare/zlib "zlib-cloudflare-${CLOUDFLARE_ZLIBVER}" || return 1
        fi
        pushd "zlib-cloudflare-${CLOUDFLARE_ZLIBVER}"
        # CVE-2022-37434 patch
        # https://bugzilla.redhat.com/show_bug.cgi?id=2116639
        if [[ ! "$(grep '(len = state->head->extra_len - state->length) <' ${DIR_TMP}/zlib-cloudflare-${CLOUDFLARE_ZLIBVER}/inflate.c)" ]]; then
            echo
            echo "Patch Nginx Cloudflare zlib for CVE-2022-37434"
            echo "https://bugzilla.redhat.com/show_bug.cgi?id=2116639"
            echo
            if [ -f "$CUR_DIR/patches/cloudflare/cloudflare-zlib-CVE-2022-37434.patch" ]; then
                patch -p1 < "$CUR_DIR/patches/cloudflare/cloudflare-zlib-CVE-2022-37434.patch"
            fi
        fi
        LAST_CFZLIB_COMMIT=$(git rev-parse --short HEAD)
        TARGET_CFZLIB_COMMIT='3944b7d'
        FALLBACK_CFZLIB_COMMIT='47f1285'
        COMMON_ANCESTOR=$(git rev-parse --short $(git merge-base HEAD ${TARGET_CFZLIB_COMMIT} 2>/dev/null) 2>/dev/null)

        if [[ "${COMMON_ANCESTOR}" = "${TARGET_CFZLIB_COMMIT}" ]]; then
            # TARGET_CFZLIB_COMMIT is the current commit or an ancestor of the current commit
            sed -i.bak 's/clean: minizip-clean/clean: #minizip-clean/' Makefile.in
        else
            # Fallback to known-good commit if target not found
            # Previous target from Oct 13, 2023 (47f1285) used as fallback
            git checkout ${FALLBACK_CFZLIB_COMMIT} 2>/dev/null || git checkout d213e64378ec4c289429145ac0e5ee35d1214cd4
        fi

        # CVE-2018-25032 patch
        # ls -lah CVE-2018-25032.patch
        # if [[ ! -f CVE-2018-25032.patch && "$LAST_CFZLIB_COMMIT" = '959b4ea' ]] || [[ "$ZLIB_STASHED" = [yY] ]]; then
        #     echo
        #     echo "Patch Cloudflare zlib CVE-2018-25032"
        #     echo
        #     wget -O CVE-2018-25032.patch https://patch-diff.githubusercontent.com/raw/cloudflare/zlib/pull/29.patch
        #     patch -p1 < CVE-2018-25032.patch
        #     echo
        # fi
        # sed -i "s|\#define ZLIB_VERSION .*|\#define ZLIB_VERSION \"${CLOUDFLARE_ZLIBVER}\"|" zlib.h
        # ldconfig
        make -f Makefile.in distclean
        if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXCOMPILE_PIE" = [yY] ]]; then
            echo
            echo "CFLAGS=$CFLAGS"
            ./configure --prefix=/usr/local/zlib-cf || return 1
            if [ ! "$(grep '^CFLAGS=' Makefile | grep -w 'fPIC')" ]; then
                sed -i '/^CFLAGS=/ s|$| -fPIC|' Makefile
            fi
        else
            echo
            echo "CFLAGS=$CFLAGS"
            ./configure --prefix=/usr/local/zlib-cf || return 1
            if [ "$(grep '^CFLAGS=' Makefile | grep -w 'fPIC')" ]; then
                sed -i '/^CFLAGS=/ s/ -fPIC$//' Makefile
            fi
        fi
        # ./configure --prefix=/usr/local/zlib-cf --static
        if [[ "$NGINXCOMPILE_PIE" = [yY] ]]; then
            echo
            echo "Before NGINXCOMPILE_PIE='y' CFLAGS=$CFLAGS"
            echo
            CFLAGS="$CFLAGS -fPIC -O2${ZLIB_DEVTOOLSET_FALLTHROUGH}${ZLIB_DEVTOOLSET_EXTRAFLAGS} -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="$CXXFLAGS -fPIC -O2${ZLIB_DEVTOOLSET_FALLTHROUGH}${ZLIB_DEVTOOLSET_EXTRAFLAGS}" LDFLAGS="$LDFLAGS -Wl,-z,relro,-z,now -pie" make${MAKETHREADS} || return 1
            echo
            echo "After NGINXCOMPILE_PIE='y' CFLAGS=$CFLAGS"
        else
            make${MAKETHREADS} || return 1
        fi
        # ps aufxwww > zlib-process.log
        if [[ "$CLOUDFLARE_ZLIBDEBUG" = [Yy] ]]; then
            make -d install || return 1
            cfzlib_check=$?
            if [[ "$(uname -m)" = 'x86_64' ]]; then
                ln -sf /usr/local/zlib-cf/lib /usr/local/zlib-cf/lib64
            fi
        else
            make install || return 1
            cfzlib_check=$?
            if [[ "$(uname -m)" = 'x86_64' ]]; then
                ln -sf /usr/local/zlib-cf/lib /usr/local/zlib-cf/lib64
            fi
        fi
        popd
        cd $install_cfzlibstartdir
        if [ -f /usr/local/lib/libz.so ]; then
            echo
            ps aufxw
            echo
            pushd "zlib-cloudflare-${CLOUDFLARE_ZLIBVER}"
            make -d uninstall
            listservices=$(lsof | grep 'libz.so' | grep 'DEL.*lib' | cut -f 1 -d ' ' | sort -u)
            for i in ${listservices[@]}; do
              if [ -d /usr/lib/systemd/system ]; then
                servicepath='/usr/lib/systemd/system/'
                systemd_yes=y
              else
                servicepath='/etc/init.d/'
              fi
              echo $i; 
              if [ "$(grep -r "$i" "$servicepath")" ]; then
                echo
                echo "restarting service due to zlib changes"
                if [[ "$systemd_yes" = 'y' && "$i" = 'mysqld' ]]; then
                    echo "${ALIAS_MYSQLADMIN} flush-tables"
                    ${ALIAS_MYSQLADMIN} flush-tables
                    sleep 10s
                    cmservice mysql status;
                    cmservice mysql restart;
                elif [[ "$i" = 'pickup' || "$i" = 'qmgr' ]]; then
                    service postfix status;
                    service postfix restart;
                elif [[ "$i" = 'memcached' ]]; then
                    memcachedrestart
                elif [[ "$i" = 'rsyslogd' ]]; then
                    service rsyslog status;
                    service rsyslog restart;
                elif [[ "$i" = 'lvmetad' ]]; then
                    service lvm2-lvmetad status
                    service lvm2-lvmetad restart
                elif [[ "$i" = 'dockerd' ]]; then
                    service docker status;
                    service docker restart;
                elif [[ "$i" = 'fail2ban-' ]]; then
                    service fail2ban status;
                    service fail2ban restart;
                elif [[ "$i" = 'nrsysmond' ]]; then
                    service newrelic-sysmond status;
                    service newrelic-sysmond restart;
                else
                    service $i status;
                    service $i restart;
                fi
              fi 
            done
            if [ -d /usr/lib/systemd/system ]; then
              servicepath='/usr/lib/systemd/system/'
              systemd_yes=y
            else
              servicepath='/etc/init.d/'
            fi
            if [ "$(ps -C pickup | grep -o pickup)" ]; then
                service postfix status;
                service postfix restart;
            fi
            if [ "$(ps -C memcached | grep -o memcached)" ]; then
                memcachedrestart
            fi
            if [[ "$systemd_yes" = 'y' ]]; then
                if [ -f /usr/lib/systemd/system/php56-php-fpm.service ]; then
                    systemctl restart php56-php-fpm.service
                fi
                if [ -f /usr/lib/systemd/system/php70-php-fpm.service ]; then
                    systemctl restart php70-php-fpm.service
                fi
                if [ -f /usr/lib/systemd/system/php71-php-fpm.service ]; then
                    systemctl restart php71-php-fpm.service
                fi
                if [ -f /usr/lib/systemd/system/php72-php-fpm.service ]; then
                    systemctl restart php72-php-fpm.service
                fi
                systemctl restart polkit
                systemctl restart systemd-udevd
                systemctl daemon-reload
                systemctl daemon-reexec
            fi
            popd
        fi

        popd
        echo
        echo "CFLAGS=$CFLAGS"
        echo "CXXFLAGS=$CXXFLAGS"
        if [[ "$NGX_DEP_GCC15" != y && "$CLANG" != [yY] ]]; then
        unset CFLAGS
        unset CXXFLAGS
        echo "CFLAGS=$CFLAGS"
        echo "CXXFLAGS=$CXXFLAGS"
        echo "zlib cloudflare installed"
        echo

    if [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
      unset CC
      unset CXX
    fi

    if [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
      unset CC
      unset CXX
    fi

    if [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
      unset CC
      unset CXX
    fi

    if [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
      unset CC
      unset CXX 
    fi
    if [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
      unset CC
      unset CXX 
    fi

    if [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/devtoolset-10/root/usr/bin/gcc && -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
      unset CC
      unset CXX
    fi
    if [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/devtoolset-11/root/usr/bin/gcc && -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -gt '407' ]]; then
      unset CC
      unset CXX
    fi

        fi
    fi
}

install_stdzlib() {
        nginx_dependency_compiler || return 1
        echo
        echo "install zlib ${NGINX_ZLIBVER}..."
        echo
        if [[ ! -f "${DIR_TMP}/${NGX_ZLIBLINKFILE}" || ! -d "${DIR_TMP}/zlib-${NGINX_ZLIBVER}" ]]; then
            nginxzlibtarball || return $?
        fi
        # CVE-2022-37434 patch
        # https://bugzilla.redhat.com/show_bug.cgi?id=2116639
        if [[ ! "$(grep '(len = state->head->extra_len - state->length) <' ${DIR_TMP}/zlib-${NGINX_ZLIBVER}/inflate.c)" ]]; then
            pushd "zlib-${NGINX_ZLIBVER}"
            echo
            echo "Patch Nginx zlib for CVE-2022-37434"
            echo "https://bugzilla.redhat.com/show_bug.cgi?id=2116639"
            echo
            if [ -f "$CUR_DIR/patches/zlib/zlib-CVE-2022-37434.patch" ]; then
                patch -p1 < "$CUR_DIR/patches/zlib/zlib-CVE-2022-37434.patch"
            fi
            popd
        fi
        # pushd "$DIR_TMP"
        # cd "zlib-${NGINX_ZLIBVER}"
        # make clean
        # ./configure
        # make${MAKETHREADS}
        # make install
        if [ -f /usr/local/lib/libz.so ]; then
            echo
            ps aufxw
            echo
            pushd "zlib-${NGINX_ZLIBVER}"
            make -d uninstall
            listservices=$(lsof | grep 'libz.so' | grep 'DEL.*lib' | cut -f 1 -d ' ' | sort -u)
            for i in ${listservices[@]}; do
              if [ -d /usr/lib/systemd/system ]; then
                servicepath='/usr/lib/systemd/system/'
                systemd_yes=y
              else
                servicepath='/etc/init.d/'
              fi
              echo $i; 
              if [ "$(grep -r "$i" "$servicepath")" ]; then
                echo
                echo "restarting service due to zlib changes"
                if [[ "$systemd_yes" != 'y' && "$i" = 'mysqld' ]]; then
                    echo "${ALIAS_MYSQLADMIN} flush-tables"
                    ${ALIAS_MYSQLADMIN} flush-tables
                    sleep 10s
                    service mysqld status;
                    service mysql restart;
                elif [[ "$i" = 'pickup' || "$i" = 'qmgr' ]]; then
                    service postfix status;
                    service postfix restart;
                elif [[ "$i" = 'memcached' ]]; then
                    memcachedrestart
                elif [[ "$i" = 'rsyslogd' ]]; then
                    service rsyslog status;
                    service rsyslog restart;
                elif [[ "$i" = 'lvmetad' ]]; then
                    service lvm2-lvmetad status
                    service lvm2-lvmetad restart
                elif [[ "$i" = 'dockerd' ]]; then
                    service docker status;
                    service docker restart;
                elif [[ "$i" = 'fail2ban-' ]]; then
                    service fail2ban status;
                    service fail2ban restart;
                elif [[ "$i" = 'nrsysmond' ]]; then
                    service newrelic-sysmond status;
                    service newrelic-sysmond restart;
                else
                    service $i status;
                    service $i restart;
                fi
              fi 
            done
            if [ -d /usr/lib/systemd/system ]; then
              servicepath='/usr/lib/systemd/system/'
              systemd_yes=y
            else
              servicepath='/etc/init.d/'
            fi
            if [ "$(ps -C pickup | grep -o pickup)" ]; then
                service postfix status;
                service postfix restart;
            fi
            if [ "$(ps -C memcached | grep -o memcached)" ]; then
                memcachedrestart
            fi
            if [[ "$systemd_yes" = 'y' ]]; then
                if [ -f /usr/lib/systemd/system/php56-php-fpm.service ]; then
                    systemctl restart php56-php-fpm.service
                fi
                if [ -f /usr/lib/systemd/system/php70-php-fpm.service ]; then
                    systemctl restart php70-php-fpm.service
                fi
                if [ -f /usr/lib/systemd/system/php71-php-fpm.service ]; then
                    systemctl restart php71-php-fpm.service
                fi
                if [ -f /usr/lib/systemd/system/php72-php-fpm.service ]; then
                    systemctl restart php72-php-fpm.service
                fi
                systemctl restart polkit
                systemctl restart systemd-udevd
                systemctl daemon-reload
                systemctl daemon-reexec
            fi
            popd
        fi
        if [[ "$(ldd $(which ccache) | grep '/usr/local/lib/libz.so.1')" ]]; then
            zlib_ccache
        fi

        # popd
        echo
        echo "zlib ${NGINX_ZLIBVER} installed"
        echo
}

nginxzlib_install() {
  nginx_dependency_compiler || return 1
  if [[ "$NGINX_ZLIBCUSTOM" = [yY] ]]; then
    CHECK_PCLMUL=$(gcc -c -Q -march=native --help=target | grep -E '[enabled]|mtune|march' | grep 'mpclmul' | grep -o enabled)
    if [[ "$CLOUDFLARE_ZLIB" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' ]]; then
        install_cfzlib || return 1
        if [[ "$cfzlib_check" -ne '0' ]]; then
            CLOUDFLARE_ZLIB='n'
            install_stdzlib || return 1
        fi
    elif [[ "$NGINX_ZLIBNG" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' ]]; then
        zlibng_install || return 1
        if [[ "$zlibng_check" -ne '0' ]]; then
            CLOUDFLARE_ZLIB='n'
            install_stdzlib || return 1
        fi
    else
        install_stdzlib || return 1
    fi
  fi
}
