cmake_alternatives() {
    if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
        if [ ! -f /usr/bin/cmake3 ]; then
            yum -q -y install cmake3
        fi
        if [[ -f /usr/bin/cmake3 && ! "$(alternatives --display cmake | grep 'link currently points to /usr/bin/cmake3')" ]]; then
        echo
        echo "setup cmake to cmake3 alternatives mapping"    
        # Nginx HTTP/3 + Quiche dependency library requires building with cmake version 3+ however
        # CentOS uses cmake 2.8 and cmake3 3.x binaries which Quiche can't find so need to setup
        # alternatives to change CentOS system cmake to link to cmake3
        alternatives --install /usr/local/bin/cmake cmake /usr/bin/cmake 30 --slave /usr/local/bin/ctest ctest /usr/bin/ctest --slave /usr/local/bin/cpack cpack /usr/bin/cpack --slave /usr/local/bin/ccmake ccmake /usr/bin/ccmake --family cmake
        alternatives --install /usr/local/bin/cmake cmake /usr/bin/cmake3 50 --slave /usr/local/bin/ctest ctest /usr/bin/ctest3 --slave /usr/local/bin/cpack cpack /usr/bin/cpack3 --slave /usr/local/bin/ccmake ccmake /usr/bin/ccmake3 --family cmake
        alternatives --set cmake /usr/bin/cmake3
        # alternatives --remove cmake /usr/bin/cmake3
        echo "cmake --version"
        cmake --version
        echo "cmake to cmake3 alternatives mapping complete"
        fi
    fi
}

opensslpatches() {
  {

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1b' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1b"
    echo "######################################################################"
    echo "ChaCha20-Poly1305 long nonces patch"
    echo "https://github.com/openssl/openssl/commit/f426625b6a"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1b-ChaCha20-Poly1305-CVE-2019-1543.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1b-ChaCha20-Poly1305-CVE-2019-1543.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1b-ChaCha20-Poly1305-CVE-2019-1543.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1b-ChaCha20-Poly1305-CVE-2019-1543.patch"
        openssl_chachalong_err=$?
        if [[ "$openssl_chachalong_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1b-ChaCha20-Poly1305-CVE-2019-1543.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$OPENSSL_TLSONETHREE_BACKPORTDRAFTS" = [yY] && "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "Backport TLS 1.3 draft 23, 26, 27, 28 support patch"
    echo "https://github.com/hakasenyang/openssl-patch/issues/8"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf openssl-1.1.1-tls13_draft.patch
    if [ -f "$CUR_DIR/patches/openssl/openssl-1.1.1-tls13_draft.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/openssl-1.1.1-tls13_draft.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/openssl-1.1.1-tls13_draft.patch"
        openssl_draftbackport_err=$?
        if [[ "$openssl_draftbackport_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/openssl-1.1.1-tls13_draft.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$OPENSSL_TLSONETHREE_BACKPORTDRAFTS" = [yY] && "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1a' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1a"
    echo "######################################################################"
    echo "Backport TLS 1.3 draft 23, 26, 27, 28 support patch"
    echo "https://github.com/hakasenyang/openssl-patch/issues/8"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf openssl-1.1.1a-tls13_draft.patch
    if [ -f "$CUR_DIR/patches/openssl/openssl-1.1.1a-tls13_draft.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/openssl-1.1.1a-tls13_draft.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/openssl-1.1.1a-tls13_draft.patch"
        openssl_draftbackport_err=$?
        if [[ "$openssl_draftbackport_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/openssl-1.1.1a-tls13_draft.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "Fix OpenSSL 1.1.1 s_server unknown TLSv1.3 identities patch"
    echo "https://github.com/openssl/openssl/issues/7433"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1-fix-tls13-s-server-unknown-psk-identity.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-fix-tls13-s-server-unknown-psk-identity.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1-fix-tls13-s-server-unknown-psk-identity.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-fix-tls13-s-server-unknown-psk-identity.patch"
        openssl_psk_err=$?
        if [[ "$openssl_psk_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1-fix-tls13-s-server-unknown-psk-identity.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "Fix OpenSSL 1.1.1 safer memory cleanup patch"
    echo "https://github.com/openssl/openssl/pull/7363"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1-safer-mem-cleanup.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-safer-mem-cleanup.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1-safer-mem-cleanup.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-safer-mem-cleanup.patch"
        openssl_safermem_err=$?
        if [[ "$openssl_safermem_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1-safer-mem-cleanup.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "Fix OpenSSL 1.1.1 ocsp memory leak patch"
    echo "https://github.com/openssl/openssl/pull/7335"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1-fix-ocsp-memleak.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-fix-ocsp-memleak.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1-fix-ocsp-memleak.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-fix-ocsp-memleak.patch"
        openssl_ocspmemleak_patch_err=$?
        if [[ "$openssl_ocspmemleak_patch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1-fix-ocsp-memleak.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "Fix OpenSSL 1.1.1 broken SNI handshake patch"
    echo "https://github.com/openssl/openssl/issues/7244"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1-sni-fix-delay-sig-algs.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-sni-fix-delay-sig-algs.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1-sni-fix-delay-sig-algs.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-sni-fix-delay-sig-algs.patch"
        openssl_sni_patch_err=$?
        if [[ "$openssl_sni_patch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1-sni-fix-delay-sig-algs.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "Reset TLS 1.3 ciphers in SSL_CTX_set_ssl_version() patch"
    echo "https://github.com/openssl/openssl/issues/7226"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1-reset-tls1.3-ciphers-SSL_CTX_set_ssl_version.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-reset-tls1.3-ciphers-SSL_CTX_set_ssl_version.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1-reset-tls1.3-ciphers-SSL_CTX_set_ssl_version.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-reset-tls1.3-ciphers-SSL_CTX_set_ssl_version.patch"
        openssl_resettls_patch_err=$?
        if [[ "$openssl_resettls_patch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1-reset-tls1.3-ciphers-SSL_CTX_set_ssl_version.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "Fix the max psk len for TLSv1.3 patch"
    echo "https://github.com/openssl/openssl/issues/7261"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1-tls13-fix-max-psk-len.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-tls13-fix-max-psk-len.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1-tls13-fix-max-psk-len.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-tls13-fix-max-psk-len.patch"
        openssl_maxpsk_err=$?
        if [[ "$openssl_maxpsk_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1-tls13-fix-max-psk-len.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

# Cache timing vulnerability in RSA Key Generation (CVE-2018-0737) patch
# https://community.centminmod.com/threads/14584/
if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.0.2o' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.0.2o"
    echo "######################################################################"
    echo "Cache timing vulnerability in RSA Key Generation (CVE-2018-0737) patch"
    echo "https://community.centminmod.com/threads/14584/"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL1.0.2o-cache-timing-rsa-key-gen.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL1.0.2o-cache-timing-rsa-key-gen.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL1.0.2o-cache-timing-rsa-key-gen.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL1.0.2o-cache-timing-rsa-key-gen.patch"
        cachersapatch_err=$?
        if [[ "$cachersapatch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL1.0.2o-cache-timing-rsa-key-gen.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

# Cache timing vulnerability in RSA Key Generation (CVE-2018-0737) patch
# https://community.centminmod.com/threads/14584/
if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.0h' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.0h"
    echo "######################################################################"
    echo "Cache timing vulnerability in RSA Key Generation (CVE-2018-0737) patch"
    echo "https://community.centminmod.com/threads/14584/"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL1.1h-cache-timing-rsa-key-gen.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL1.1h-cache-timing-rsa-key-gen.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL1.1h-cache-timing-rsa-key-gen.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL1.1h-cache-timing-rsa-key-gen.patch"
        cachersapatch_err=$?
        if [[ "$cachersapatch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL1.1h-cache-timing-rsa-key-gen.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi 

# Equal Cipher Preference Group patch for 64bit systems only
# OpenSSL1.1g-equal-preference-cipher-groups.patch
if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "$OPENSSLEQUALCIPHER_PATCH" = [yY] && "${OPENSSL_VERSION}" = '1.1.0g' ]]; then
    # disable CLOUDFLARE_PATCHSSL for smart chacha20 due to conflicts and not being needed
    # https://community.centminmod.com/posts/57919/
    CLOUDFLARE_PATCHSSL='n'
    echo
    echo  "######################################################################"
    echo "Patching OpenSSL 1.1.0g"
    echo  "######################################################################"
    echo "OpenSSL 1.1.0g Equal Cipher Preference Group patch"
    echo "https://community.centminmod.com/posts/57916/"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL1.1g-equal-preference-cipher-groups.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL1.1g-equal-preference-cipher-groups.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL1.1g-equal-preference-cipher-groups.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL1.1g-equal-preference-cipher-groups.patch"
        equalcipherprefpatch_err=$?
        if [[ "$equalcipherprefpatch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL1.1g-equal-preference-cipher-groups.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        else
            echo
            cecho "patch success, need to change your ssl_cipher config for HTTPS vhost to the following:" $boldyellow
            echo
            echo "ssl_ciphers '[ECDHE-ECDSA-AES128-GCM-SHA256|ECDHE-ECDSA-CHACHA20-POLY1305|ECDHE-RSA-AES128-GCM-SHA256|ECDHE-RSA-CHACHA20-POLY1305]:ECDHE+AES128:RSA+AES128:ECDHE+AES256:RSA+AES256:ECDHE+3DES:RSA+3DES';"
            echo
        fi
    fi
    popd
    echo
fi

# ECDSA performance patch https://community.centminmod.com/posts/57725/
if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "$OPENSSLECDSA_PATCH" = [yY] && "${OPENSSL_VERSION}" = '1.1.0g' ]] || [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "$OPENSSLECDSA_PATCH" = [yY] && "${OPENSSL_VERSION}" = '1.1.0h' ]]; then
    echo
    echo  "######################################################################"
    echo "Patching OpenSSL 1.1.0h"
    echo  "######################################################################"
    echo "30-40% performance improvement patch for ECDSA"
    echo "https://community.centminmod.com/posts/57725/"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL1.1g-improve-ECDSA-sign-30-40.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL1.1g-improve-ECDSA-sign-30-40.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL1.1g-improve-ECDSA-sign-30-40.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL1.1g-improve-ECDSA-sign-30-40.patch"
        ecdsapatch_err=$?
        if [[ "$ecdsapatch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL1.1g-improve-ECDSA-sign-30-40.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

# ECDSA performance patch https://community.centminmod.com/posts/57725/
if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "$OPENSSLECDSA_PATCH" = [yY] && "${OPENSSL_VERSION}" = '1.1.0i' ]] || [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "$OPENSSLECDSA_PATCH" = [yY] && "${OPENSSL_VERSION}" = '1.1.0j' ]]; then
    echo
    echo  "######################################################################"
    echo "Patching OpenSSL 1.1.0i"
    echo  "######################################################################"
    echo "30-40% performance improvement patch for ECDSA"
    echo "https://community.centminmod.com/posts/57725/"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL1.1i-improve-ECDSA-sign-30-40.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL1.1i-improve-ECDSA-sign-30-40.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL1.1i-improve-ECDSA-sign-30-40.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL1.1i-improve-ECDSA-sign-30-40.patch"
        ecdsapatch_err=$?
        if [[ "$ecdsapatch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL1.1i-improve-ECDSA-sign-30-40.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

# ECDHX25519 performance patch for 64bit systems only
# OpenSSL1.1g-double-performance-ecdhx-25519.patch
if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "$OPENSSLECDHX_PATCH" = [yY] && "${OPENSSL_VERSION}" = '1.1.0g' ]] || [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "$OPENSSLECDHX_PATCH" = [yY] && "${OPENSSL_VERSION}" = '1.1.0h' ]] || [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "$OPENSSLECDHX_PATCH" = [yY] && "${OPENSSL_VERSION}" = '1.1.0i' ]]; then
    echo
    echo  "######################################################################"
    echo "Patching OpenSSL 1.1.0g"
    echo  "######################################################################"
    echo "ECDHX 25519 performance patch"
    echo "https://community.centminmod.com/posts/57726/"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL1.1g-double-performance-ecdhx-25519.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL1.1g-double-performance-ecdhx-25519.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL1.1g-double-performance-ecdhx-25519.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL1.1g-double-performance-ecdhx-25519.patch"
        ecdhxapatch_err=$?
        if [[ "$ecdhxapatch_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL1.1g-double-performance-ecdhx-25519.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

# release buffer patch CVE-2010-5298
if [[ "${OPENSSL_VERSION}" = '1.0.1g' ]]; then
    echo  "######################################################################"
    echo "Patching OpenSSL 1.0.1g"
    echo  "######################################################################"
    echo "CVE-2010-5298"
    echo "http://www.cvedetails.com/cve/CVE-2010-5298/"
    echo  "######################################################################"
    pushd ssl
    rm -rf releasebuffer.patch
    wget -${ipv_forceopt}v ${LOCALCENTMINMOD_MIRROR}/centminmodparts/openssl/patches/releasebuffer.patch
    patch < releasebuffer.patch
    popd
    echo  "######################################################################"
    echo  "OpenSSL 1.0.1g patched"
    echo  "######################################################################"
fi

if [[ "${OPENSSL_VERSION}" = '1.1.0xx' || "${OPENSSL_VERSION}" = '1.0.2i' || "${OPENSSL_VERSION}" = '1.0.2m' ]] || [[ "$TLSONETHREE" = [yY] ]] || [[ "$(grep -w 'tls1_3' Configure)" ]]; then
    # cloudflare patch chacha20 support does not seem to
    # work with openssl 1.0.2i
    # https://community.centminmod.com/posts/36691/
    CLOUDFLARE_PATCHSSL='n'
fi

if [[ "$(uname -m)" != 'x86_64' ]]; then
    # cloudflare patch chacha20 support does not seem to
    # work on 32bit OSes only 64bit
    CLOUDFLARE_PATCHSSL='n'
fi

DETECTOPENSSL_ONEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2)
DETECTOPENSSL_ONEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-3 | grep -o 1.1.1)
DETECTOPENSSL_THREEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.0)
DETECTOPENSSL_THREEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.1)
DETECTOPENSSL_THREETWO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.2)
DETECTOPENSSL_THREETHREE=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.3)
DETECTOPENSSL_THREEFOUR=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.4)

# if [[ "$PRIORITIZE_CHACHA_OPENSSL" = [yY] && "$DETECTOPENSSL_ONEONE" = '1.1.1' ]] ; then
if [[ "$PRIORITIZE_CHACHA_OPENSSL" = [yY] && "${OPENSSL_VERSION}" = '1.1.1' ]] || [[ "$PRIORITIZE_CHACHA_OPENSSL" = [yY] && "${OPENSSL_VERSION}" = '1.1.1a' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "bassie OpenSSL 1.1.1 Prioritize Chacha20 patch"
    echo "https://community.centminmod.com/threads/15708/"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL1.1.1-prioritize-chacha-feature.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL1.1.1-prioritize-chacha-feature.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL1.1.1-prioritize-chacha-feature.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL1.1.1-prioritize-chacha-feature.patch"
        openssl_prioritize_chacha_err=$?
        if [[ "$openssl_prioritize_chacha_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL1.1.1-prioritize-chacha-feature.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi # PRIORITIZE_CHACHA_OPENSSL

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1"
    echo "######################################################################"
    echo "Timing vulnerability in ECDSA signature generation (CVE-2018-0735) patch"
    echo "https://www.openssl.org/news/secadv/20181029.txt"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1-ECDSA-signature-gen-CVE-2018-0735.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-ECDSA-signature-gen-CVE-2018-0735.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1-ECDSA-signature-gen-CVE-2018-0735.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1-ECDSA-signature-gen-CVE-2018-0735.patch"
        openssl_ecdsatiming_err=$?
        if [[ "$openssl_ecdsatiming_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1-ECDSA-signature-gen-CVE-2018-0735.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$(uname -m)" = 'x86_64' && "$LIBRESSL_SWITCH" = [nN] && "${OPENSSL_VERSION}" = '1.1.1d' ]]; then
    echo
    echo "######################################################################"
    echo "Patching OpenSSL 1.1.1d"
    echo "######################################################################"
    echo "fix rsaz_512_sqr overflow bug on x86_64 (CVE-2019-1551) patch"
    echo "https://www.openssl.org/news/secadv/20191206.txt"
    echo  "######################################################################"
    pushd "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
    rm -rf OpenSSL-1.1.1d-CVE-2019-1551.patch
    if [ -f "$CUR_DIR/patches/openssl/OpenSSL-1.1.1d-CVE-2019-1551.patch" ]; then
        cecho "patch -p1 < $CUR_DIR/patches/openssl/OpenSSL-1.1.1d-CVE-2019-1551.patch" $boldyellow
        patch -p1 < "$CUR_DIR/patches/openssl/OpenSSL-1.1.1d-CVE-2019-1551.patch"
        openssl_rsaz_512_sqr_err=$?
        if [[ "$openssl_rsaz_512_sqr_err" -ne '0' ]]; then
            cecho "patch failed, revert patch $CUR_DIR/patches/openssl/OpenSSL-1.1.1d-CVE-2019-1551.patch" $boldyellow
            pushd "$DIR_TMP"
            rm -rf "openssl-${OPENSSL_VERSION}"
            tar xzf "openssl-${OPENSSL_VERSION}.tar.gz"
            popd
        fi
    fi
    popd
    echo
fi

if [[ "$CLOUDFLARE_PATCHSSL" = [yY] && "$DETECTOPENSSL_ONEZERO" = '1.0' ]]; then
    # if [[ "${OPENSSL_VERSION}" = '1.0.1h' ]]; then
        if [ -f "$(which figlet)" ]; then
            figlet -ckf standard "Cloudflare Chacha20 Patch"
        fi
        echo  "######################################################################"
        echo "Patching OpenSSL 1.0.2o"
        echo  "######################################################################"
        echo "Cloudflare ChaCha20 patch"
        echo "https://github.com/cloudflare/sslconfig/blob/master/patches/openssl__chacha20_poly1305_draft_and_rfc_ossl102j.patch"
        echo "only Android 5 will support ChaCha20 if using Cloudflare Patch"
        echo  "######################################################################"
        # check if cpu supports avx2 (Intel Xeon E5 v3 and Xeon E3 v5) & implement 
        # cloudflare openssl 1.0.2+ patch with optimized avx2 seal if cpu supports it
        AVXTWO_CHECK=$(grep -o --color avx2 /proc/cpuinfo | uniq >/dev/null 2>&1; echo $?)
        # pushd ssl
        OPESSLCFPATCH_NAME='openssl__chacha20_poly1305_draft_and_rfc_ossl102j.patch'
        rm -rf "${OPESSLCFPATCH_NAME}"
        AVXTWO_CHECK=1
        if [[ "$AVXTWO_CHECK" = '0' ]]; then
            OPENSSLCFPATCHLINK="https://raw.githubusercontent.com/cloudflare/sslconfig/optimize_chacha_poly/patches/${OPESSLCFPATCH_NAME}"
        else
            OPENSSLCFPATCHLINK="https://raw.githubusercontent.com/cloudflare/sslconfig/master/patches/${OPESSLCFPATCH_NAME}"
        fi
        
        # fallback mirror if github down, use gitlab mirror
        curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "${OPENSSLCFPATCHLINK}" | grep 'HTTP\/' | egrep '200' >/dev/null 2>&1
        OPENSSLCFPATCH_CURLCHECK=$?
        if [[ "$OPENSSLCFPATCH_CURLCHECK" != '0' ]]; then
            if [[ "$AVXTWO_CHECK" = '0' ]]; then
                OPENSSLCFPATCHLINK="https://gitlab.com/centminmod-github-mirror/sslconfig/raw/upstream/optimize_chacha_poly/patches/${OPESSLCFPATCH_NAME}"
            else
                OPENSSLCFPATCHLINK="https://gitlab.com/centminmod-github-mirror/sslconfig/raw/master/patches/${OPESSLCFPATCH_NAME}"
            fi
        fi
        wget -${ipv_forceopt}v --no-check-certificate "$OPENSSLCFPATCHLINK"

        if [ ! -f crypto/chacha20_poly1305/chacha20.c ]; then
            patch -p1 < "${OPESSLCFPATCH_NAME}"
        fi
        # rm -rf openssl__chacha20_poly1305_cf.patch
        # wget -${ipv_forceopt}v --no-check-certificate https://raw.githubusercontent.com/cloudflare/sslconfig/master/patches/openssl__chacha20_poly1305_cf.patch
        # patch -p1 < openssl__chacha20_poly1305_cf.patch
        if [ -f crypto/chacha20_poly1305/chacha20.c ]; then
            # check /svr-setup/openssl-1.0.2g/crypto/chacha20_poly1305/chacha20.c exists
            OPEENSSL_CFPATCHED='y'
            echo  "######################################################################"
            echo  "OpenSSL 1.0.2o patched"
            echo  "######################################################################"
            if [ -f "$(which figlet)" ]; then
                figlet -ckf standard "Cloudflare Chacha20 Patched"
            fi
        else
            echo  "######################################################################"
            echo  "OpenSSL 1.0.2j not patched"
            echo  "######################################################################"
            if [ -f "$(which figlet)" ]; then
                figlet -ckf standard "Cloudflare Chacha20 Not Patched"
            fi
        fi
        # popd
    # fi
fi # CLOUDFLARE_PATCHSSL

if [[ "$CLOUDFLARE_PATCHSSL" = [yY] && "$DETECTOPENSSL_ONEZERO" = '1.1' ]] && [[ "$DETECTOPENSSL_ONEONE" != '1.1.1' ]] ; then
    if [[ "$TLSONETHREE" != [yY] ]]; then
        if [ -f "$(which figlet)" ]; then
            figlet -ckf standard "Cloudflare OpenSSL 1.1 Smarter Chacha20 Patch"
        fi
        echo "######################################################################"
        echo "Patching OpenSSL 1.1.0 branch"
        echo "######################################################################"
        echo "Cloudflare Smart ChaCha20 patch"
        echo "https://community.centminmod.com/posts/35727/"
        echo "only support ChaCha20 if client's preferred cipher"
        echo "######################################################################"
        echo "$CUR_DIR/patches/openssl/chacha20-smarter.patch"
        if [ -f "$CUR_DIR/patches/openssl/chacha20-smarter.patch" ]; then
            patch -p1 < "$CUR_DIR/patches/openssl/chacha20-smarter.patch"
            echo  "######################################################################"
            echo  "OpenSSL 1.1.0 branch Smart Chacha20 patched"
            echo  "######################################################################"
            if [ -f "$(which figlet)" ]; then
                figlet -ckf standard "Cloudflare OpenSSL 1.1 Smarter Chacha20 Patched"
            fi
        fi
    else
        echo "######################################################################"
        echo "TLSONETHREE='y' : Skip Cloudflare Smart ChaCha20 patch"
        echo "######################################################################"
    fi
fi # CLOUDFLARE_PATCHSSL

# nginx only links this OpenSSL source when OPENSSL_SYSTEM_USE is not 'y', the same
# condition nginx_configure.inc checks before it adds the nginx-ssl-fingerprint module
if [[ "$NGINX_TLS_FINGERPRINT" = [yY] && "$DETECTOPENSSL_ONEONE" && "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$OPENSSL_SYSTEM_USE" != [yY] ]] && [[ "$AWS_LC_SWITCH" = [nN] ]] && [[ "$LIBRESSL_SWITCH" = [nN] ]] && [[ "$BORINGSSL_SWITCH" = [nN] ]]; then
    if [ -f "$(which figlet)" ]; then
         figlet -ckf standard "OpenSSL 1.1.1 branch nginx-ssl-fingerprint module Patch"
     fi
     echo "######################################################################"
     echo "Patching OpenSSL 1.1.1 branch"
     echo "######################################################################"
     echo "patching OpenSSL for nginx-ssl-fingerprint module"
     echo "######################################################################"
     echo "DETECTOPENSSL_ONEONE=$DETECTOPENSSL_ONEONE"
     NGX_FINGERPRINT_DIR='nginx-ssl-fingerprint'
     if [ ! -f openssl_nginx_fingerprint.patch ]; then
        wget -4 https://github.com/centminmod/nginx-ssl-fingerprint/raw/master/patches/openssl.1_1_1.patch -O openssl_nginx_fingerprint.patch
     fi
     if [ -f openssl_nginx_fingerprint.patch ]; then
         cecho "patching OpenSSL for nginx-ssl-fingerprint module" $boldyellow
         cecho "patch -p1 < openssl_nginx_fingerprint.patch" $boldyellow
         patch -p1 < openssl_nginx_fingerprint.patch
         # the patch adds a public libssl function without a util/libssl.num entry,
         # so util/mkdef.pl stops the shared build at libssl.map. Number it after the
         # last entry, with that entry's version tag (mkdef.pl rejects a lower one)
         if grep -q 'SSL_client_hello_get_ja3_data' include/openssl/ssl.h && ! grep -q '^SSL_client_hello_get_ja3_data ' util/libssl.num; then
           read -r ja3_num ja3_ver < <(awk '$2 ~ /^[0-9]+$/ && $2 > n {n = $2; v = $3} END {print n + 1, v}' util/libssl.num)
           printf 'SSL_client_hello_get_ja3_data %s\t%s\tEXIST::FUNCTION:\n' "$ja3_num" "$ja3_ver" >> util/libssl.num
         fi
         echo  "######################################################################"
         echo  "OpenSSL 1.1.1 branch nginx-ssl-fingerprint module patched"
         echo  "######################################################################"
         if [ -f "$(which figlet)" ]; then
             figlet -ckf standard "OpenSSL 1.1.1 branch nginx-ssl-fingerprint module patched"
         fi
     fi
fi

  } 2>&1 | tee "${CENTMINLOGDIR}/patch_opensslpatches_${DT}.log"
}

# OpenSSL 1.1.1w: apply the security fixes AlmaLinux 9 backports to compat-openssl11,
# plus upstream's CVE-2024-9143 fix, which RHEL does not need because it builds without
# binary field curves (patches/openssl/almalinux-1.1.1w/series). This is Red Hat's
# selection of fixes, not every 1.1.1 CVE published since upstream's last 1.1.1w
# release. It runs in installopenssl's own shell, not inside opensslpatches' tee pipe,
# so the result reaches the caller, and before $STATICLIBSSL is replaced. All or
# nothing: a set that does not apply cleanly is skipped with a warning, or stops the
# build when OPENSSL_ALMA_PATCHES_STRICT='y'.
OPENSSL_ALMA_PATCHES_STAMP='.centminmod-openssl-patches'

openssl_alma_patches_series_id() {
  local series="${CUR_DIR}/patches/openssl/almalinux-1.1.1w/series"
  [[ -f "$series" ]] || return 1
  sha256sum "$series" | cut -c1-12
}

# 0 when the installed OpenSSL 1.1.1w build lacks the current patch set, or, when Nginx
# compiles OpenSSL from source, its source tree is unpatched: openssldownload extracts
# the tarball over it on every Nginx upgrade
openssl_alma_patches_pending() {
  local dir="${CUR_DIR}/patches/openssl/almalinux-1.1.1w" stamp="${OPENSSL_CUSTOMPATH}/${OPENSSL_ALMA_PATCHES_STAMP}" id last
  [[ "$OPENSSL_ALMA_PATCHES" = [yY] && "$OPENSSL_VERSION" = '1.1.1w' ]] || return 1
  id=$(openssl_alma_patches_series_id) || return 1
  grep -qx "series=${id}" "$stamp" 2>/dev/null || return 0
  if [[ "$OPENSSL_SYSTEM_USE" != [yY] ]] && grep -qx 'status=applied' "$stamp" && [[ -d "${DIR_TMP}/openssl-${OPENSSL_VERSION}" ]]; then
    last=$(awk '$1 == "patch" {f = $3} END {print f}' "${dir}/series")
    # --force: never treat an unpatched tree as an already reversed patch
    ( cd "${DIR_TMP}/openssl-${OPENSSL_VERSION}" && patch -p1 -R --dry-run --force --fuzz=0 -s -i "${dir}/${last}" ) >/dev/null 2>&1 || return 0
  fi
  return 1
}

openssl_alma_patches_skip() {
  OPENSSL_ALMA_PATCH_STATUS='skipped'
  cecho "WARNING: OpenSSL ${OPENSSL_VERSION} security fixes NOT applied: $1" $boldyellow
  if [[ "$OPENSSL_ALMA_PATCHES_STRICT" = [yY] ]]; then
    cecho "OPENSSL_ALMA_PATCHES_STRICT='y': stopping before ${STATICLIBSSL} is replaced" $boldyellow
    return 1
  fi
  cecho "WARNING: building upstream OpenSSL ${OPENSSL_VERSION} without them" $boldyellow
  return 0
}

# run right after installopenssl extracts ${DIR_TMP}/openssl-${OPENSSL_VERSION}
openssl_alma_patches() {
  local dir="${CUR_DIR}/patches/openssl/almalinux-1.1.1w" tree="${DIR_TMP}/openssl-${OPENSSL_VERSION}" work want got f
  OPENSSL_ALMA_PATCH_STATUS=''
  [[ "$OPENSSL_VERSION" = '1.1.1w' ]] || return 0
  if [[ "$OPENSSL_ALMA_PATCHES" != [yY] ]]; then
    OPENSSL_ALMA_PATCH_STATUS='disabled'
    return 0
  fi
  echo
  echo "Applying OpenSSL ${OPENSSL_VERSION} security fixes from patches/openssl/almalinux-1.1.1w"
  OPENSSL_ALMA_SERIES_ID=$(openssl_alma_patches_series_id) || { openssl_alma_patches_skip "${dir}/series not found"; return $?; }
  command -v patch >/dev/null 2>&1 || { openssl_alma_patches_skip "patch command not found"; return $?; }
  [[ -n "$DIR_TMP" && -d "$tree" ]] || { openssl_alma_patches_skip "${tree} not found"; return $?; }
  want=$(awk '$1 == "tarball" {print $2}' "${dir}/series")
  got=$(sha256sum "${DIR_TMP}/${OPENSSL_LINKFILE}" 2>/dev/null | cut -d' ' -f1)
  [[ -n "$want" && "$got" = "$want" ]] || { openssl_alma_patches_skip "${OPENSSL_LINKFILE} sha256 ${got:-missing} does not match ${want}"; return $?; }
  # later patches depend on earlier ones: apply the whole set to a copy, then swap it in
  work="${tree}.alma-patches"
  rm -rf "$work"
  cp -a "$tree" "$work" || { openssl_alma_patches_skip "could not copy ${tree}"; return $?; }
  while read -r want f; do
    got=$(sha256sum "${dir}/${f}" 2>/dev/null | cut -d' ' -f1)
    if [[ "$got" != "$want" ]]; then
      rm -rf "$work"
      openssl_alma_patches_skip "${f} sha256 ${got:-missing} does not match the series file"
      return $?
    fi
    if ! ( cd "$work" && patch -p1 --forward --batch --fuzz=0 --no-backup-if-mismatch -s -i "${dir}/${f}" ); then
      rm -rf "$work"
      openssl_alma_patches_skip "${f} did not apply cleanly"
      return $?
    fi
    echo "  applied ${f}"
  done < <(awk '$1 == "patch" {print $2, $3}' "${dir}/series")
  cd "$DIR_TMP" && rm -rf "$tree" && mv "$work" "$tree" && cd "$tree" || exit 1
  OPENSSL_ALMA_PATCH_STATUS='applied'
  echo "OpenSSL ${OPENSSL_VERSION} security fixes applied (series ${OPENSSL_ALMA_SERIES_ID})"
}

# record which patch set the installed build carries, read by openssl_alma_patches_pending
openssl_alma_patches_stamp() {
  [[ -n "$OPENSSL_ALMA_PATCH_STATUS" ]] || return 0
  printf 'series=%s\nstatus=%s\n' "${OPENSSL_ALMA_SERIES_ID:-none}" "$OPENSSL_ALMA_PATCH_STATUS" > "${STATICLIBSSL}/${OPENSSL_ALMA_PATCHES_STAMP}"
}

crypto_gcc() {
    if [[ "$CRYPTO_DEVTOOLSETGCC" = [yY] ]]; then
      if [[ "$NGX_LDMOLD" = [yY] ]]; then
        mold_check
        if [ -f /usr/bin/mold ]; then
          if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]]; then 
            MOLD_LINKER_OPT=' -fuse-ld=mold'
          else
            MOLD_LINKER_OPT=' -B/usr/bin/mold'
          fi
        elif [ -f /usr/local/libexec/mold ]; then
          MOLD_LINKER_OPT=' -B/usr/local/libexec/mold'
        else
          NGX_LDMOLD='n'
          MOLD_LINKER_OPT=""
        fi
      else
        MOLD_LINKER_OPT=""
      fi
      if [[ "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' ]]; then
        enable_gcc_toolset15 || return 1
        export CC="${CC}${MOLD_LINKER_OPT}"
        export CXX="${CXX}${MOLD_LINKER_OPT}"
      elif [[ "$CENTOS_NINE" -eq '9' && "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-15/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-15/root/usr/bin/g++ ]]; then
        scl_install
        enable_gcc_toolset15 || return 1
        CRYPTODEVTOOLSETFIFTTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETFIFTTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-15/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-15/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-15/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-15/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_NINE" -eq '9' && "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFOURTEEN" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-14/enable
        CRYPTODEVTOOLSETFOURTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETFOURTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-14/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-14/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-14/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-14/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_NINE" -eq '9' && "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETTHIRTEEN" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-13/enable
        CRYPTODEVTOOLSETTHIRTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTHIRTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-13/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-13/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-13/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-13/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETTWELVE" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-12/enable
        CRYPTODEVTOOLSETTWELVE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTWELVE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-15/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-15/root/usr/bin/g++ ]]; then
        scl_install
        enable_gcc_toolset15 || return 1
        CRYPTODEVTOOLSETFIFTTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETFIFTTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-15/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-15/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-15/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-15/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFOURTEEN" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-14/enable
        CRYPTODEVTOOLSETFOURTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETFOURTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-14/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-14/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-14/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-14/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTHIRTEEN" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-13/enable
        CRYPTODEVTOOLSETTHIRTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTHIRTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-13/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-13/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-13/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-13/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETTWELVE" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-12/enable
        CRYPTODEVTOOLSETTWELVE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTWELVE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETELEVEN" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-11/enable
        CRYPTODEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETELEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-11/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-11/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-11/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-11/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETTEN" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-10/enable
        CRYPTODEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-10/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-10/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-10/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-10/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETNINE" = [yY] ]] && [[ ! -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/gcc-toolset-9/enable
        CRYPTODEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [yY] ]] && [[ ! -f /opt/rh/devtoolset-11/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-11/enable
        CRYPTODEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETELEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETTEN" = [yY] ]] && [[ ! -f /opt/rh/devtoolset-10/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-10/enable
        CRYPTODEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SIX" -eq '6' && "$DEVTOOLSETTEN" = [yY] ]] && [[ ! -f /opt/rh/devtoolset-10/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-10/enable
        CRYPTODEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]]; then
        source /opt/gcc9/enable
        CRYPTODEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result'
        CRYPTODEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/gcc9/bin/gcc"
            export CXX="ccache /opt/gcc9/bin/g++"
        else
            export CC="/opt/gcc9/bin/gcc"
            export CXX="/opt/gcc9/bin/g++"
        fi
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]]; then
        source /opt/gcc8/enable
        CRYPTODEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        CRYPTODEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/gcc8/bin/gcc"
            export CXX="ccache /opt/gcc8/bin/g++"
        else
            export CC="/opt/gcc8/bin/gcc"
            export CXX="/opt/gcc8/bin/g++"
        fi
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETNINE" = [yY] ]] && [[ ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-9/enable
        CRYPTODEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result'
        CRYPTODEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_NINE" -eq '9' && "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-15/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-15/root/usr/bin/g++ ]]; then
        enable_gcc_toolset15 || return 1
        CRYPTODEVTOOLSETFIFTTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETFIFTTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-15/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-15/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-15/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-15/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_NINE" -eq '9' && "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFOURTEEN" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-14/enable
        CRYPTODEVTOOLSETFOURTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETFOURTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-14/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-14/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-14/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-14/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_NINE" -eq '9' && "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETTHIRTEEN" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-13/enable
        CRYPTODEVTOOLSETTHIRTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTHIRTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-13/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-13/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-13/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-13/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETTWELVE" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-12/enable
        CRYPTODEVTOOLSETTWELVE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTWELVE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-15/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-15/root/usr/bin/g++ ]]; then
        enable_gcc_toolset15 || return 1
        CRYPTODEVTOOLSETFIFTTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETFIFTTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-15/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-15/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-15/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-15/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFOURTEEN" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-14/enable
        CRYPTODEVTOOLSETFOURTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETFOURTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-14/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-14/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-14/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-14/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTHIRTEEN" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-13/enable
        CRYPTODEVTOOLSETTHIRTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTHIRTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-13/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-13/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-13/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-13/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETTWELVE" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-12/enable
        CRYPTODEVTOOLSETTWELVE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTWELVE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0  -Wno-error=implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-unused-result -Wno-return-local-addr -Wno-maybe-uninitialized -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-deprecated-declarations -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-12/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-12/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-12/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-12/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETELEVEN" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-11/enable
        CRYPTODEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETELEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-11/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-11/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-11/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-11/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETTEN" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-10/enable
        CRYPTODEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
        which gcc
        which g++
        unset CC
        unset CXX
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            export CC="ccache /opt/rh/gcc-toolset-10/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="ccache /opt/rh/gcc-toolset-10/root/usr/bin/g++${MOLD_LINKER_OPT}"
        else
            export CC="/opt/rh/gcc-toolset-10/root/usr/bin/gcc${MOLD_LINKER_OPT}"
            export CXX="/opt/rh/gcc-toolset-10/root/usr/bin/g++${MOLD_LINKER_OPT}"
        fi
      elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
        source /opt/rh/gcc-toolset-9/enable
        CRYPTODEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [yY] ]] && [[ -f /opt/rh/devtoolset-11/root/usr/bin/gcc || -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-11/enable
        CRYPTODEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETELEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETTEN" = [yY] ]] && [[ -f /opt/rh/devtoolset-10/root/usr/bin/gcc || -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-10/enable
        CRYPTODEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SIX" -eq '6' && "$DEVTOOLSETTEN" = [yY] ]] && [[ -f /opt/rh/devtoolset-10/root/usr/bin/gcc || -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-10/enable
        CRYPTODEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result'
        CRYPTODEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/rh/devtoolset-9/root/usr/bin/gcc || -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-9/enable
        CRYPTODEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result'
        CRYPTODEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-8/enable
        CRYPTODEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        CRYPTODEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/rh/devtoolset-8/root/usr/bin/gcc || -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-8/enable
        CRYPTODEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        CRYPTODEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETSEVEN" = [yY] ]] && [[ ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-7/enable
        CRYPTODEVTOOLSETSEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        CRYPTODEVTOOLSETSEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETSEVEN" = [yY] ]] && [[ -f /opt/rh/devtoolset-7/root/usr/bin/gcc || -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        scl_install
        source /opt/rh/devtoolset-7/enable
        CRYPTODEVTOOLSETSEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0'
        CRYPTODEVTOOLSETSEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wformat=0'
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETSIX" = [yY] ]] && [[ ! -f /opt/rh/devtoolset-6/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        scl_install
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETSIX" != [yY] ]] && [[ ! -f /opt/rh/devtoolset-4/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-4/root/usr/bin/g++ ]]; then
        scl_install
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-6/enable
        scl_install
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
      elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]] && [[ "$DEVTOOLSETSIX" != [yY] ]] && [[ -f /opt/rh/devtoolset-4/root/usr/bin/gcc && -f /opt/rh/devtoolset-4/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-4/enable
        scl_install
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
      fi
    fi
    if [[ "$CRYPTO_DEVTOOLSETGCC" = [yY] ]]; then
        # intel specific
        CPUVENDOR=$(cat /proc/cpuinfo | awk '/vendor_id/ {print $3}' | sort -u | head -n1)
        SSECHECK=$(gcc -c -Q -march=native --help=target | awk '/  -msse/ {print $2}' | head -n1)
        CPU_MARCH=$(gcc -c -Q -march=native --help=target | awk '/  -march/ {print $2}' | head -n1 )
        CPUMODELNO=$(grep -v 'model name' /proc/cpuinfo | awk -F ": " '/model/ {print $2}' | uniq)
        SSEFOURTWOCHECK=$(grep -o sse4_2 /proc/cpuinfo | sort -u | wc -l)
        MARCHCHECK=$(gcc -c -Q -march=native --help=target | awk '/  -march=/ {print $2}' | head -n1)
        gcc --version | tee ${CENTMINLOGDIR}/gcc_crypto_native.log
        gcc -c -Q -march=native --help=target | egrep '\[enabled\]|mtune|march|mfpmath' | tee -a ${CENTMINLOGDIR}/gcc_crypto_native.log
        \cp -a "${CENTMINLOGDIR}/gcc_crypto_native.log" "${CENTMINLOGDIR}/gcc_crypto_native_${DT}.log"
        
        if [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' && "$SSECHECK" = '[enabled]' ]]; then
            CCM=64
            CRYPTOGCC_OPT="-m${CCM} -march=${MARCH_TARGET}${CRYPTODEVTOOLSETSEVEN_FALLTHROUGH}${CRYPTODEVTOOLSETSEVEN_EXTRAFLAGS}${CRYPTODEVTOOLSETEIGHT_FALLTHROUGH}${CRYPTODEVTOOLSETEIGHT_EXTRAFLAGS}${CRYPTODEVTOOLSETNINE_FALLTHROUGH}${CRYPTODEVTOOLSETNINE_EXTRAFLAGS}${CRYPTODEVTOOLSETTEN_FALLTHROUGH}${CRYPTODEVTOOLSETTEN_EXTRAFLAGS}${CRYPTODEVTOOLSETELEVEN_FALLTHROUGH}${CRYPTODEVTOOLSETELEVEN_EXTRAFLAGS}${CRYPTODEVTOOLSETTWELVE_FALLTHROUGH}${CRYPTODEVTOOLSETTWELVE_EXTRAFLAGS}${CRYPTODEVTOOLSETTHIRTEEN_FALLTHROUGH}${CRYPTODEVTOOLSETTHIRTEEN_EXTRAFLAGS}${CRYPTODEVTOOLSETFOURTEEN_FALLTHROUGH}${CRYPTODEVTOOLSETFOURTEEN_EXTRAFLAGS}${CRYPTODEVTOOLSETFIFTTEEN_FALLTHROUGH}${CRYPTODEVTOOLSETFIFTTEEN_EXTRAFLAGS}"
            # if only 1 cpu thread use -O2 to keep compile times sane
            if [[ "$CPUS" = '1' ]]; then
            export CFLAGS="-O2 $CRYPTOGCC_OPT -pipe"
            else
            export CFLAGS="-O3 $CRYPTOGCC_OPT -pipe"
            fi
            export CXXFLAGS="$CFLAGS"
        fi
    fi
    if [[ "$CRYPTO_DEVTOOLSETGCC" = [yY] && "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' ]]; then
      if [[ " $CFLAGS " != *' -std='* ]]; then
        export CFLAGS="$CFLAGS -std=gnu17"
      fi
    fi

}

crypto_gccunset() {
if [[ "$CRYPTO_DEVTOOLSETGCC" = [yY] ]]; then
    unset CC
    unset CXX
    unset CFLAGS
    unset CXXFLAGS
    export CC="ccache /usr/bin/gcc"
    export CXX="ccache /usr/bin/g++"
    if [[ "$CENTOS_SIX" -eq '6' ]]; then
      # CentOS 6 system GCC 4.4.7 can't build later nginx dependencies, use newest installed devtoolset GCC
      for dts in 9 8 7; do
        if [[ -f "/opt/rh/devtoolset-${dts}/root/usr/bin/gcc" && -f "/opt/rh/devtoolset-${dts}/root/usr/bin/g++" ]]; then
          export CC="ccache /opt/rh/devtoolset-${dts}/root/usr/bin/gcc"
          export CXX="ccache /opt/rh/devtoolset-${dts}/root/usr/bin/g++"
          break
        fi
      done
    fi
fi
}

perl_ipc_cmd_install() {
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ ! -f /usr/share/perl5/vendor_perl/IPC/Cmd.pm ]]; then
    # required for OpenSSL 3.x
    yum -y install perl-IPC-Cmd || return 1
  fi
  # Modern OpenSSL needs this separately packaged Perl core module.
  if [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' ]] && ! perl -MTime::Piece -e 1 >/dev/null 2>&1; then
    yum -y install perl-Time-Piece || return 1
  fi
}

installopenssl() {
    perl_ipc_cmd_install || exit 1

if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
  OPENSSL_VERSION_CUSTOMCONFIG=$(awk -F "'" '/^OPENSSL_VERSION=/ {print $2}' "${CONFIGSCANBASE}/custom_config.inc")
  if [[ "${OPENSSL_VERSION}" = '1.1.0j' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0j' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0i' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0h' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0g' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0f' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0e' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0d' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0c' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0b' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0a' ]]; then
    # force old OpenSSL 1.1.0 branch versions to newer
    # 1.1.1 branch if detected as some folks hardcode override
    # OPENSSL_VERSION variable in /etc/centminmod/custom_config.inc
    # and forget to update them and over time they are out of sync
    # with OPENSSL_VERSION updated and set in centmin.sh
    #
    # also OpenSSL 1.1.0j seems to be failing Nginx compiles so this
    # is a workaround to jump to 1.1.1a working version for now
    OPENSSL_VERSION="$OPENSSL_VERSION_OLDOVERRIDE"
    OPENSSL_LINKFILE="openssl-${OPENSSL_VERSION}.tar.gz"
    OPENSSL_LINK="https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/${OPENSSL_LINKFILE}"
  fi
fi

    # clean up recent no-tls1_3 bug
    # https://community.centminmod.com/posts/63295/
    if [ -d /usr/local/ssl ]; then
        echo "clean up no-tls1_3 bug /usr/local/ssl"
        echo "https://community.centminmod.com/posts/63295/"
        rm -rf /usr/local/ssl
    fi
    if [ -d /usr/local/lib/engines-1.1 ]; then
        echo "clean up no-tls1_3 bug /usr/local/lib/engines-1.1"
        echo "https://community.centminmod.com/posts/63295/"
        rm -rf /usr/local/lib/engines-1.1
    fi
    if [ -d /usr/local/include/openssl ]; then
        echo "clean up no-tls1_3 bug /usr/local/include/openssl"
        echo "https://community.centminmod.com/posts/63295/"
        rm -rf /usr/local/include/openssl
    fi
    if [ -f /usr/local/bin/openssl ]; then
        echo "clean up no-tls1_3 bug /usr/local/bin/openssl"
        echo "https://community.centminmod.com/posts/63295/"
        rm -rf /usr/local/bin/openssl
    fi
    if [ -f /usr/local/bin/c_rehash ]; then
        echo "clean up no-tls1_3 bug /usr/local/bin/c_rehash"
        echo "https://community.centminmod.com/posts/63295/"
        rm -rf /usr/local/bin/c_rehash
    fi
    if [ -f /usr/local/lib/libssl.a ]; then
        echo "clean up old /usr/local/lib/libssl.a"
        rm -rf /usr/local/lib/libssl.a
        ldconfig
    fi
    if [ -f /usr/local/lib/libcrypto.a ]; then
        echo "clean up old /usr/local/lib/libcrypto.a"
        rm -rf /usr/local/lib/libcrypto.a
        ldconfig
    fi

    if [[ "$ORESTY_LUANGINX" = [yY] ]]; then
        # lua nginx 0.10.7 and lower not compatible with openssl 1.1.x branch
        # so fall back to 1.0.2 branch if lua nginx module is enabled
        OPENSSL_VERSION="$OPENSSL_VERSIONFALLBACK"
    fi
    DETECTOPENSSL_ONEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2)
    DETECTOPENSSL_ONEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-3 | grep -o 1.1.1)
    DETECTOPENSSL_THREEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.0)
    DETECTOPENSSL_THREEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.1)
    DETECTOPENSSL_THREETWO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.2)
    DETECTOPENSSL_THREETHREE=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.3)
    DETECTOPENSSL_THREEFOUR=$(echo $OPENSSL_VERSION  | cut -d . -f1-2 | grep -o 3.4)
    echo
    echo "Detected OpenSSL Version: ${DETECTOPENSSL_ONEZERO} ${DETECTOPENSSL_ONEONE} ${DETECTOPENSSL_THREEZERO} ${DETECTOPENSSL_THREEONE} ${DETECTOPENSSL_THREETWO} ${DETECTOPENSSL_THREETHREE} ${DETECTOPENSSL_THREEFOUR}"
    echo
    if [[ "$LIBRESSL_SWITCH" = [yY] ]] && [[ "$BORINGSSL_SWITCH" = [nN] ]]; then
        libresslinstallstarttime=$(TZ=UTC date +%s.%N)

        if [ -f "$(which figlet)" ]; then
            figlet -ckf standard "Compiling LibreSSL"
        fi

        cd $DIR_TMP
        echo "Compiling LibreSSL..."
        cd libressl-${LIBRESSL_VERSION}
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        if [ ! -f configure ]; then
            # https://github.com/libressl-portable/portable/issues/99
            # sed -i 's|patch -p0 < patches\/tls.h.patch|patch -R -p0 < patches\/tls.h.patch|g' update.sh
            bash autogen.sh
        fi
        if [[ "$CLANG" = [yY] ]]; then
            if [[ "$CENTOS_SIX" = '6' && ! -f /usr/bin/clang ]] || [[ "$CENTOS_SEVEN" = '7' && ! -f /bin/clang ]]; then
                time $YUMDNFBIN -q -y install clang clang-devel${DISABLEREPO_DNF}
            fi
            # ccache compiler has some initial overhead for compiles but speeds up subsequent
            # recompiles. however on initial install ccache has no benefits, so for initial
            # centmin mod install disabling ccache will in theory speed up first time installs
            if [[ "$INITIALINSTALL" != [yY] ]]; then              
                export CC="ccache /usr/bin/clang -ferror-limit=0"
                export CXX="ccache /usr/bin/clang++ -ferror-limit=0"
                export CCACHE_CPP2=yes
                CLANG_CFLAGOPT='-Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-implicit-function-declaration -Wno-incompatible-library-redeclaration -Wno-format -Wno-incompatible-pointer-types -Wno-undefined-inline -Wno-unused-function -Wno-int-conversion -Wno-implicit-function-declaration -Wno-incompatible-library-redeclaration -Wno-format -Wno-non-literal-null-conversion'
                CFLAGS="$CLANG_CFLAGOPT"
            else
                export CC="/usr/bin/clang -ferror-limit=0"
                export CXX="/usr/bin/clang++ -ferror-limit=0"
                # export CCACHE_CPP2=yes
                CLANG_CFLAGOPT='-Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-implicit-function-declaration -Wno-incompatible-library-redeclaration -Wno-format -Wno-incompatible-pointer-types -Wno-undefined-inline -Wno-unused-function -Wno-int-conversion -Wno-implicit-function-declaration -Wno-incompatible-library-redeclaration -Wno-format -Wno-non-literal-null-conversion'
                CFLAGS="$CLANG_CFLAGOPT"
            fi
        else
            export CC="ccache gcc"
            export CXX="ccache g++"
            export CCACHE_CPP2=yes
            CLANG_CFLAGOPT=""
            CFLAGS=""
        fi
        crypto_gcc || exit 1
        ./configure --prefix=/opt/libressl
        # make${MAKETHREADS} check
        make${MAKETHREADS}
        make install
        if [[ "$?" = '0' ]]; then
            ln -s /opt/libressl/lib /opt/libressl/lib64
        else
            rm -rf /opt/libressl/lib64
        fi
        cp -a /etc/pki/tls/openssl.cnf /etc/pki/tls/openssl.cnf-bakb4libressl
        ln -s /etc/pki/tls/openssl.cnf /etc/ssl/openssl.cnf
        \cp -Rpf /etc/ssl/certs/* /opt/libressl/etc/ssl/certs/
        \cp -Pf /etc/pki/tls/cert.pem /opt/libressl/etc/ssl/

        if [[ "$CLANG" = [yY] ]]; then
            unset CC
            unset CXX
            unset CFLAGS
            #unset CCACHE_CPP2
            export CC="ccache gcc"
            export CXX="ccache g++"
            CLANG_CFLAGOPT=""
            CFLAGS=""            
        fi
        crypto_gccunset
        libresslinstallendtime=$(TZ=UTC date +%s.%N)
        LIBRESSLINSTALLTIME=$(echo "scale=2;$libresslinstallendtime - $libresslinstallstarttime"|bc )

        echo "" >> ${CENTMINLOGDIR}/centminmod_libresslinstalltime_${DT}.log
        echo "LibreSSL Install Time: $LIBRESSLINSTALLTIME seconds" >> ${CENTMINLOGDIR}/centminmod_libresslinstalltime_${DT}.log
        ls -lah ${CENTMINLOGDIR}/centminmod_libresslinstalltime_${DT}.log
    elif [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]] && [[ "$AWS_LC_SWITCH" = [nN] ]] && [[ "$LIBRESSL_SWITCH" = [nN] ]] && [[ "$BORINGSSL_SWITCH" = [nN] ]]; then
      if [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
        opensslinstallstarttime=$(TZ=UTC date +%s.%N)

        if [ -f "$(which figlet)" ]; then
            figlet -ckf standard "Compiling OpenSSL quictls fork"
        fi
        DETECTOPENSSL_ONEONE=$(echo $OPENSSL_QUIC_VERSION  | cut -d . -f1-3 | grep -o 1.1.1)
        DETECTOPENSSL_THREEZERO=$(echo $OPENSSL_QUIC_VERSION  | cut -d . -f1-2 | grep -o 3.0)
        DETECTOPENSSL_THREEONE=$(echo $OPENSSL_QUIC_VERSION  | cut -d . -f1-2 | grep -o 3.1)
        DETECTOPENSSL_THREETWO=$(echo $OPENSSL_QUIC_VERSION  | cut -d . -f1-2 | grep -o 3.2)
        DETECTOPENSSL_THREETHREE=$(echo $OPENSSL_QUIC_VERSION  | cut -d . -f1-2 | grep -o 3.3)
        DETECTOPENSSL_THREEFOUR=$(echo $OPENSSL_QUIC_VERSION  | cut -d . -f1-2 | grep -o 3.4)

        # Install OpenSSL
        cd $DIR_TMP
        echo "Compiling OpenSSL quictls fork..."
        
        if [[ "$CENTOS_EIGHT" = '8' && ! -f /usr/bin/pod2html ]]; then
            $YUMDNFBIN -q -y install perl-Pod-Html
        fi
        if [[ "$CENTOS_NINE" = '9' ]] && [[ ! -f /usr/share/perl5/FindBin.pm ]]; then
            $YUMDNFBIN -q -y install perl-FindBin
        fi
        if [[ "$CENTOS_EIGHT" = '8' ]] && [[ ! -f /usr/share/perl5/FindBin.pm ]]; then
            $YUMDNFBIN -q -y install perl-interpreter
        fi
        if [ ! -f /usr/bin/makedepend ]; then
            time $YUMDNFBIN -q -y install imake${DISABLEREPO_DNF}
        fi
        CLOUDFLARE_ZLIB_OPENSSL='n'
        if [[ "$CLOUDFLARE_ZLIB_OPENSSL" = [yY] && "$CLOUDFLARE_ZLIB" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' && -d /usr/local/zlib-cf ]]; then
            OPENSSL_CFZLIB_OPT=' -I/usr/local/zlib-cf/include -L/usr/local/zlib-cf/lib'
            OPENSSL_CFZLIB_RPATH='/usr/local/zlib-cf:'
            echo "OPENSSL_CFZLIB_OPT = $OPENSSL_CFZLIB_OPT"
            echo "OPENSSL_CFZLIB_RPATH = $OPENSSL_CFZLIB_RPATH"
        else
            echo "OPENSSL_CFZLIB_OPT = $OPENSSL_CFZLIB_OPT"
            echo "OPENSSL_CFZLIB_RPATH = $OPENSSL_CFZLIB_RPATH"
        fi

        # OPENSSL_QUIC_VERSION='OpenSSL_1_1_1s+quic'
        # OPENSSL_QUIC_VERSION='openssl-3.0.5+quic'
        OPENSSL_QUIC_DIR='openssl-quic-nginx'
        OPENSSL_QUIC_CUSTOMPATH=/opt/openssl-quic
        rm -rf "${DIR_TMP}/${OPENSSL_QUIC_DIR}"
        if [ ! -d "$OPENSSL_QUIC_DIR" ]; then
            git clone --depth 1 -b "$OPENSSL_QUIC_VERSION" https://github.com/quictls/openssl "$OPENSSL_QUIC_DIR"
        fi
        echo
        echo "cloned to $OPENSSL_QUIC_DIR"
        ls -lAh "$OPENSSL_QUIC_DIR"

        export STATICLIBSSL="${OPENSSL_QUIC_CUSTOMPATH}"
        cd "${DIR_TMP}/${OPENSSL_QUIC_DIR}"

        rm -rf "$STATICLIBSSL"
        mkdir -p "$STATICLIBSSL"
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        # opensslpatches
        crypto_gcc || exit 1
        # Conditional shared library support for PHP 8.3.26+ compatibility
        # When PHP_CUSTOMSSL_FORCE='y', build shared libraries to support PHP dynamic linking
        # Default: no-shared (static only) - maintains nginx static linking compatibility
        if [[ "$PHP_CUSTOMSSL_FORCE" = [yY] ]]; then
            OPENSSL_SHARED_OPT="shared"
            echo "Building OpenSSL with shared libraries (PHP_CUSTOMSSL_FORCE='y')"
        else
            OPENSSL_SHARED_OPT="no-shared"
            echo "Building OpenSSL with static libraries only (default)"
        fi
        if [[ "$(uname -m)" = 'x86_64' ]]; then
            ECNISTP_CHECK=$(gcc -dM -E - </dev/null | grep __SIZEOF_INT128__)
            if [[ "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
                ECNISTP_OPT=' enable-ec_nistp_64_gcc_128'
            else
                ECNISTP_OPT=""
            fi
            if [[ "$c" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' || "$DETECTOPENSSL_ONEONE" = '1_1_1' ]]; then
                # openssl 1.1.0 unsupported flag enable-tlsext
                if [[ "$OPENSSL_TLSONETHREE" = [yY] && "$(grep -w 'tls1_3' Configure)" ]]; then
                    TLSONETHREEOPT=' enable-tls1_3'
                    TLSONETHREE_DETECT='y'
                else
                    # https://wiki.openssl.org/index.php/TLS1.3
                    if [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
                        TLSONETHREEOPT=" no-tls1_3"
                    else
                        TLSONETHREEOPT=""
                    fi
                    TLSONETHREE_DETECT='n'
                fi
                # openssl 1.1. use new native threading API
                # https://www.openssl.org/news/cl110.txt
                if [[ "${OPENSSL_THREADS}" = [nN] ]]; then
                    OPENSSL_THREADSOPT=' no-threads'
                elif [[ "${OPENSSL_THREADS}" = [yY] ]]; then
                    OPENSSL_THREADSOPT=""
                elif [[ ! "${OPENSSL_THREADS}" ]]; then
                    OPENSSL_THREADSOPT=""
                fi
                echo "./config -Wl,--enable-new-dtags,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${TLSONETHREEOPT}${OPENSSL_THREADSOPT}${OPENSSL_CFZLIB_OPT}"
                ./config -Wl,--enable-new-dtags,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${TLSONETHREEOPT}${OPENSSL_THREADSOPT}${OPENSSL_CFZLIB_OPT}
            elif [[ "$DETECTOPENSSL_THREEZERO" = '3.0' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            elif [[ "$DETECTOPENSSL_THREEONE" = '3.1' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            elif [[ "$DETECTOPENSSL_THREETWO" = '3.2' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            elif [[ "$DETECTOPENSSL_THREETHREE" = '3.3' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            elif [[ "$DETECTOPENSSL_THREEFOUR" = '3.4' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            else
                echo "./config --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL enable-tlsext${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl, -rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./config --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL enable-tlsext${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl, -rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            fi
        else
            if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
                # openssl 1.1.0 unsupported flag enable-tlsext
                if [[ "$OPENSSL_TLSONETHREE" = [yY] && "$(grep -w 'tls1_3' Configure)" ]]; then
                    TLSONETHREEOPT=' enable-tls1_3'
                    TLSONETHREE_DETECT='y'
                else
                    # https://wiki.openssl.org/index.php/TLS1.3
                    if [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
                        TLSONETHREEOPT=" no-tls1_3"
                    else
                        TLSONETHREEOPT=""
                    fi
                    TLSONETHREE_DETECT='n'
                fi
                echo "./config -Wl,--enable-new-dtags,-rpath=${STATICLIBSSL}/lib --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${TLSONETHREEOPT}"
                ./config -Wl,--enable-new-dtags,-rpath=${STATICLIBSSL}/lib --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${TLSONETHREEOPT}
            else
                echo "./config --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL enable-tlsext"
                ./config --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL enable-tlsext
            fi
        fi
        if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
            make${MAKETHREADS}
        else
            make depend
            make
        fi
        # make install
        make install_sw
        if [[ "$?" = '0' ]]; then
          if [[ "$DETECTOPENSSL_THREEZERO" = '3.0' ]] || [[ "$DETECTOPENSSL_THREEONE" = '3.1' ]] || [[ "$DETECTOPENSSL_THREETWO" = '3.2' ]] || [[ "$DETECTOPENSSL_THREETHREE" = '3.3' ]] || [[ "$DETECTOPENSSL_THREEFOUR" = '3.4' ]]; then
            # OpenSSL 3.x installed to lib64
            ln -s "${STATICLIBSSL}/lib64" "${STATICLIBSSL}/lib"
          else
            # Older OpenSSL versions might still install to lib
            ln -s "${STATICLIBSSL}/lib" "${STATICLIBSSL}/lib64"
          fi
        else
          rm -rf "${STATICLIBSSL}/lib64"
        fi
        mkdir -p "${OPENSSL_QUIC_CUSTOMPATH}/certs/"
        \cp -Rpf /etc/ssl/certs/* "${OPENSSL_QUIC_CUSTOMPATH}/certs/"
        \cp -Pf /etc/pki/tls/cert.pem "${OPENSSL_QUIC_CUSTOMPATH}/"
        if [[ -f "${DIR_TMP}/${OPENSSL_QUIC_DIR}/apps/openssl.cnf" && ! -f "${OPENSSL_QUIC_CUSTOMPATH}/openssl.cnf" ]]; then
            \cp -af "${DIR_TMP}/${OPENSSL_QUIC_DIR}/apps/openssl.cnf" "${OPENSSL_QUIC_CUSTOMPATH}/openssl.cnf"
        fi
        crypto_gccunset
        echo
        echo "Check ${DIR_TMP}/${OPENSSL_QUIC_DIR}"
        echo "ls -lah ${DIR_TMP}/${OPENSSL_QUIC_DIR}"
        ls -lah "${DIR_TMP}/${OPENSSL_QUIC_DIR}"
        echo
        opensslinstallendtime=$(TZ=UTC date +%s.%N)
        OPENSSLINSTALLTIME=$(echo "scale=2;$opensslinstallendtime - $opensslinstallstarttime"|bc )

        echo "" >> ${CENTMINLOGDIR}/centminmod_opensslinstalltime_${DT}.log
        echo "OpenSSL quictls fork Install Time: $OPENSSLINSTALLTIME seconds" >> ${CENTMINLOGDIR}/centminmod_opensslinstalltime_${DT}.log
        ls -lah ${CENTMINLOGDIR}/centminmod_opensslinstalltime_${DT}.log
        if [ -f configdata.pm ]; then
            ./configdata.pm -d > ${CENTMINLOGDIR}/centminmod_opensslinstall_configdata_${DT}.log
        fi
      else
        echo "Skip OpenSSL quictls fork Compile OPENSSLVER_CHECK=$OPENSSLVER_CHECK matches OPENSSL_VERSION=$OPENSSL_VERSION" | tee "${CENTMINLOGDIR}/centminmod_opensslinstall_skipped_${DT}.log"
      fi
    elif [[ "$AWS_LC_SWITCH" = [nN] ]] && [[ "$LIBRESSL_SWITCH" = [nN] ]] && [[ "$BORINGSSL_SWITCH" = [nN] ]]; then
      OPENSSLVER_CHECK=$(/opt/openssl/bin/openssl version | awk '{print $2}')
      if [[ "$OPENSSLVER_CHECK" != "$OPENSSL_VERSION" ]] || [[ "$OPENSSL_FORCECOMPILE" = [yY] ]] || [[ "$NGINX_TLS_FINGERPRINT" = [yY] && "$OPENSSL_SYSTEM_USE" != [yY] ]] || openssl_alma_patches_pending; then
        opensslinstallstarttime=$(TZ=UTC date +%s.%N)

        if [ -f "$(which figlet)" ]; then
            figlet -ckf standard "Compiling OpenSSL"
        fi
        echo
        gcc -v
        echo
        # Install OpenSSL
        cd $DIR_TMP
        echo "Compiling OpenSSL..."
        echo
        echo "Detected OpenSSL Version: ${DETECTOPENSSL_ONEZERO} ${DETECTOPENSSL_ONEONE} ${DETECTOPENSSL_THREEZERO} ${DETECTOPENSSL_THREEONE} ${DETECTOPENSSL_THREETWO} ${DETECTOPENSSL_THREETHREE}"
        echo
        if [[ "$CENTOS_EIGHT" = '8' && ! -f /usr/bin/pod2html ]]; then
            $YUMDNFBIN -q -y install perl-Pod-Html
        fi
        if [[ "$CENTOS_NINE" = '9' ]] && [[ ! -f /usr/share/perl5/FindBin.pm ]]; then
            $YUMDNFBIN -q -y install perl-FindBin
        fi
        if [[ "$CENTOS_EIGHT" = '8' ]] && [[ ! -f /usr/share/perl5/FindBin.pm ]]; then
            $YUMDNFBIN -q -y install perl-interpreter
        fi
        if [ ! -f /usr/bin/makedepend ]; then
            time $YUMDNFBIN -q -y install imake${DISABLEREPO_DNF}
        fi
        CLOUDFLARE_ZLIB_OPENSSL='n'
        if [[ "$CLOUDFLARE_ZLIB_OPENSSL" = [yY] && "$CLOUDFLARE_ZLIB" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' && -d /usr/local/zlib-cf ]]; then
            OPENSSL_CFZLIB_OPT=' -I/usr/local/zlib-cf/include -L/usr/local/zlib-cf/lib'
            OPENSSL_CFZLIB_RPATH='/usr/local/zlib-cf:'
            echo "OPENSSL_CFZLIB_OPT = $OPENSSL_CFZLIB_OPT"
            echo "OPENSSL_CFZLIB_RPATH = $OPENSSL_CFZLIB_RPATH"
        else
            echo "OPENSSL_CFZLIB_OPT = $OPENSSL_CFZLIB_OPT"
            echo "OPENSSL_CFZLIB_RPATH = $OPENSSL_CFZLIB_RPATH"
        fi
    
        #-- Build static openssl
        if [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" != [yY] ]] && [[ "$DETECTOPENSSL_ONEONE" != '1.1.1' ]] ; then
            OPENSSL_CUSTOMPATH='/opt/openssl-tls1.3'
            export STATICLIBSSL="${OPENSSL_CUSTOMPATH}"
            cd "$DIR_TMP"
            rm -rf ${DIR_TMP}/openssl-tls1.3
            git clone https://github.com/openssl/openssl/ openssl-tls1.3
            cd ${DIR_TMP}/openssl-tls1.3
        else
            export STATICLIBSSL="${OPENSSL_CUSTOMPATH}"
            rm -rf "${DIR_TMP}/openssl-${OPENSSL_VERSION}"
            tar xzf "${OPENSSL_LINKFILE}" || exit 1
            cd "${DIR_TMP}/openssl-${OPENSSL_VERSION}" || exit 1
            openssl_alma_patches || exit 1
        fi
        rm -rf "$STATICLIBSSL"
        mkdir -p "$STATICLIBSSL"
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        opensslpatches
        crypto_gcc || exit 1
        if [[ "$(uname -m)" = 'x86_64' ]]; then
            ECNISTP_CHECK=$(gcc -dM -E - </dev/null | grep __SIZEOF_INT128__)
            if [[ "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
                ECNISTP_OPT=' enable-ec_nistp_64_gcc_128'
            else
                ECNISTP_OPT=""
            fi
            if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
                # openssl 1.1.0 unsupported flag enable-tlsext
                if [[ "$OPENSSL_TLSONETHREE" = [yY] && "$(grep -w 'tls1_3' Configure)" ]]; then
                    TLSONETHREEOPT=' enable-tls1_3'
                    TLSONETHREE_DETECT='y'
                else
                    # https://wiki.openssl.org/index.php/TLS1.3
                    if [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
                        TLSONETHREEOPT=" no-tls1_3"
                    else
                        TLSONETHREEOPT=""
                    fi
                    TLSONETHREE_DETECT='n'
                fi
                # openssl 1.1. use new native threading API
                # https://www.openssl.org/news/cl110.txt
                if [[ "${OPENSSL_THREADS}" = [nN] ]]; then
                    OPENSSL_THREADSOPT=' no-threads'
                elif [[ "${OPENSSL_THREADS}" = [yY] ]]; then
                    OPENSSL_THREADSOPT=""
                elif [[ ! "${OPENSSL_THREADS}" ]]; then
                    OPENSSL_THREADSOPT=""
                fi
                echo "./config -Wl,--enable-new-dtags,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT}${ECNISTP_OPT}${TLSONETHREEOPT}${OPENSSL_THREADSOPT}${OPENSSL_CFZLIB_OPT}"
                ./config -Wl,--enable-new-dtags,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT}${ECNISTP_OPT}${TLSONETHREEOPT}${OPENSSL_THREADSOPT}${OPENSSL_CFZLIB_OPT}
            elif [[ "$DETECTOPENSSL_THREEZERO" = '3.0' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            elif [[ "$DETECTOPENSSL_THREEONE" = '3.1' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            elif [[ "$DETECTOPENSSL_THREETWO" = '3.2' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            elif [[ "$OPENSSL_VERSION" = 3.* ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            elif [[ "$DETECTOPENSSL_THREEFOUR" = '3.4' ]]; then
                echo "./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./Configure --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} ${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl,-rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            else
                echo "./config --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} enable-tlsext${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl, -rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib"
                ./config --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} enable-tlsext${ECNISTP_OPT}${OPENSSL_CFZLIB_OPT} -Wl, -rpath=${OPENSSL_CFZLIB_RPATH}${STATICLIBSSL}/lib
            fi
        else
            if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
                # openssl 1.1.0 unsupported flag enable-tlsext
                if [[ "$OPENSSL_TLSONETHREE" = [yY] && "$(grep -w 'tls1_3' Configure)" ]]; then
                    TLSONETHREEOPT=' enable-tls1_3'
                    TLSONETHREE_DETECT='y'
                else
                    # https://wiki.openssl.org/index.php/TLS1.3
                    if [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
                        TLSONETHREEOPT=" no-tls1_3"
                    else
                        TLSONETHREEOPT=""
                    fi
                    TLSONETHREE_DETECT='n'
                fi
                echo "./config -Wl,--enable-new-dtags,-rpath=${STATICLIBSSL}/lib --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT}${TLSONETHREEOPT}"
                ./config -Wl,--enable-new-dtags,-rpath=${STATICLIBSSL}/lib --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT}${TLSONETHREEOPT}
            else
                echo "./config --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} enable-tlsext"
                ./config --prefix=$STATICLIBSSL --openssldir=$STATICLIBSSL ${OPENSSL_SHARED_OPT} enable-tlsext
            fi
        fi
        OPENSSL_CONFIGURE_STATUS=$?
        if [[ "$OPENSSL_CONFIGURE_STATUS" -ne 0 ]]; then
            echo "ERROR: OpenSSL configure failed." >&2
            exit "$OPENSSL_CONFIGURE_STATUS"
        fi
        if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
            make${MAKETHREADS} || exit 1
        else
            make depend || exit 1
            make || exit 1
        fi
        # make install
        make install_sw || exit 1
        if [[ "$?" = '0' ]]; then
          if [[ "$OPENSSL_VERSION" = 3.* ]]; then
            # OpenSSL 3.x installed to lib64
            ln -s "${STATICLIBSSL}/lib64" "${STATICLIBSSL}/lib"
          else
            # Older OpenSSL versions might still install to lib
            ln -s "${STATICLIBSSL}/lib" "${STATICLIBSSL}/lib64"
          fi
        else
          rm -rf "${STATICLIBSSL}/lib64"
        fi
        openssl_alma_patches_stamp
        mkdir -p /opt/openssl/certs/
        \cp -Rpf /etc/ssl/certs/* /opt/openssl/certs/
        \cp -Pf /etc/pki/tls/cert.pem /opt/openssl/
        if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" && ! -f /opt/openssl/openssl.cnf ]]; then
            \cp -af "${DIR_TMP}/openssl-${OPENSSL_VERSION}/apps/openssl.cnf" /opt/openssl/openssl.cnf
        fi
        if [[ "$NGX_LDMOLD" = [yY] ]]; then
            echo
            readelf -p .comment /opt/openssl/bin/openssl
        fi
        crypto_gccunset
        opensslinstallendtime=$(TZ=UTC date +%s.%N)
        OPENSSLINSTALLTIME=$(echo "scale=2;$opensslinstallendtime - $opensslinstallstarttime"|bc )

        echo "" >> ${CENTMINLOGDIR}/centminmod_opensslinstalltime_${DT}.log
        echo "OpenSSL Install Time: $OPENSSLINSTALLTIME seconds" >> ${CENTMINLOGDIR}/centminmod_opensslinstalltime_${DT}.log
        ls -lah ${CENTMINLOGDIR}/centminmod_opensslinstalltime_${DT}.log
        if [ -f configdata.pm ]; then
            ./configdata.pm -d > ${CENTMINLOGDIR}/centminmod_opensslinstall_configdata_${DT}.log
        fi
      else
        echo "Skip OpenSSL Compile OPENSSLVER_CHECK=$OPENSSLVER_CHECK matches OPENSSL_VERSION=$OPENSSL_VERSION" | tee "${CENTMINLOGDIR}/centminmod_opensslinstall_skipped_${DT}.log"
      fi
    elif [[ "$AWS_LC_SWITCH" = [yY] && "$BORINGSSL_SWITCH" = [nN] ]]; then
        aws_lc_installstarttime=$(TZ=UTC date +%s.%N)
        OPENSSL_SYSTEM_USE='n'
        crypto_gcc || exit 1
        dnf install -y cmake3 ninja-build clang perl golang
        if [ -f "$(which figlet)" ]; then
            figlet -ckf standard "Compiling AWS-LC"
        fi

        echo "Compiling AWS-LC..."
        cmake_alternatives
        pushd "${DIR_TMP}"
        rm -rf aws-lc
        rm -rf aws-lc-build
        git clone https://github.com/aws/aws-lc
        cd aws-lc
        git checkout $AWS_LC_VERSION -b $AWS_LC_VERSION
        cd ../
        mkdir aws-lc-build && cd aws-lc-build
        unset CC
        unset CXX
        unset CFLAGS
        export CMAKE_C_COMPILER="gcc"
        export CMAKE_CXX_COMPILER="g++"
        export CC="gcc"
        export CXX="g++"
        # export GO_EXECUTABLE="/usr/local/go/bin/go"
        mkdir -p /home/buildtmp
        chmod 1777 /home/buildtmp
        export TMPDIR=/home/buildtmp
        # ln -s /usr/local/go/bin/go /usr/local/bin/go
        echo
        ninja clean
        echo "time cmake3 -GNinja -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=TRUE -DBUILD_SHARED_LIBS=1 -DCMAKE_INSTALL_PREFIX=${AWS_LC_DIR}/aws-lc-install -DCMAKE_INSTALL_RPATH=/opt/aws-lc-install/lib64 -DCMAKE_INSTALL_RPATH_USE_LINK_PATH=TRUE ../aws-lc"
        time cmake3 -GNinja -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=TRUE -DBUILD_SHARED_LIBS=1 -DCMAKE_INSTALL_PREFIX=${AWS_LC_DIR}/aws-lc-install -DCMAKE_INSTALL_RPATH=/opt/aws-lc-install/lib64 -DCMAKE_INSTALL_RPATH_USE_LINK_PATH=TRUE ../aws-lc
        if [[ "$AWS_LC_SWITCH_BUILD_TESTS" = [yY] ]]; then
            echo
            echo "time ninja-build run_tests"
            time ninja-build run_tests
        fi
        echo
        echo "time ninja-build install"
        time ninja-build install
        unset TMPDIR
        aws_lc_installendtime=$(TZ=UTC date +%s.%N)
        AWS_LC_INSTALLTIME=$(echo "scale=2;$aws_lc_installendtime - $aws_lc_installstarttime"|bc )

        echo "" >> ${CENTMINLOGDIR}/centminmod_aws_lc_installtime_${DT}.log
        echo "AWS-LC Install Time: $AWS_LC_INSTALLTIME seconds" >> ${CENTMINLOGDIR}/centminmod_aws_lc_installtime_${DT}.log
        ls -lah ${CENTMINLOGDIR}/centminmod_aws_lc_installtime_${DT}.log
        popd
    elif [[ "$BORINGSSL_SWITCH" = [yY] && "$AWS_LC_SWITCH" = [nN] ]]; then
        boringsslinstallstarttime=$(TZ=UTC date +%s.%N)
        OPENSSL_SYSTEM_USE='n'
        crypto_gcc || exit 1
        if [ -f "$(which figlet)" ]; then
            figlet -ckf standard "Compiling BoringSSL"
        fi

        if [ ! -f /usr/local/go/bin/go ]; then
            # if golang is not detected BoringSSL switch will be disabled
            # and default to using OpenSSL 1.0.2+
            # BORINGSSL_SWITCH='n'
            if [ -f /usr/local/src/centminmod/addons/golang.sh ]; then
                /usr/local/src/centminmod/addons/golang.sh install
                . /root/.bashrc
                if [[ "$(id -u)" -ne '0' ]]; then
                    . $HOME/.bashrc
                fi
            fi
        fi

        echo "Compiling BoringSSL..."
        cmake_alternatives
        # cd $DIR_TMP
        pushd "${BORINGSSL_DIR}"
        rm -rf ${BORINGSSL_DIR}/boringssl
        time git clone https://boringssl.googlesource.com/boringssl
        # time git clone https://github.com/google/boringssl.git
        cd boringssl
        mkdir -p build
        cd build
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            rm -rf CMakeCache.txt
        fi
        unset CC
        unset CXX
        unset CFLAGS
        export CMAKE_C_COMPILER="gcc"
        export CMAKE_CXX_COMPILER="g++"
        export CC="gcc"
        export CXX="g++"
        export GO_EXECUTABLE="/usr/local/go/bin/go"
        mkdir -p /home/buildtmp
        chmod 1777 /home/buildtmp
        export TMPDIR=/home/buildtmp
        # sed -i 's|set(GO_EXECUTABLE "go")|set(GO_EXECUTABLE "\/usr\/local\/go\/bin\/go")|' ${BORINGSSL_DIR}/boringssl/CMakeLists.txt
        ln -s /usr/local/go/bin/go /usr/local/bin/go
        if [[ "$BORINGSSL_SHARED" = [yY] ]]; then
            cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=TRUE -DBUILD_TESTING=OFF -DBUILD_SHARED_LIBS=1 ..
        else
            cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=TRUE -DBUILD_TESTING=OFF ..
        fi
        # cmake -DCMAKE_BUILD_TYPE=Release ..
        # re-enable TLS 1.3 draft 23 /28 support
        # sed -i 's|tls13_rfc = 0|tls13_all = 0|' ${BORINGSSL_DIR}/boringssl/include/openssl/ssl.h
        # sed -i 's|  tls13_all,|  tls13_rfc,|' ${BORINGSSL_DIR}/boringssl/include/openssl/ssl.h
        # sed -i 's|tls13_variant_t tls13_variant = tls13_rfc;|tls13_variant_t tls13_variant = tls13_all;|g' ${BORINGSSL_DIR}/boringssl/ssl/internal.h
        make${MAKETHREADS}
        mkdir -p ${BORINGSSL_DIR}/boringssl/.openssl/lib
        cd ${BORINGSSL_DIR}/boringssl/.openssl
        ln -s ../include
        # BoringSSL now puts its libraries and the bssl tool directly in build/
        if [[ "$BORINGSSL_SHARED" = [yY] ]]; then
            cp ${BORINGSSL_DIR}/boringssl/build/libcrypto.so ${BORINGSSL_DIR}/boringssl/build/libssl.so ${BORINGSSL_DIR}/boringssl/.openssl/lib
        else
            cp ${BORINGSSL_DIR}/boringssl/build/libcrypto.a ${BORINGSSL_DIR}/boringssl/build/libssl.a ${BORINGSSL_DIR}/boringssl/.openssl/lib
        fi
        ls -lah ${BORINGSSL_DIR}/boringssl/.openssl/lib
        ls -lah ${BORINGSSL_DIR}/boringssl/.openssl
        # symlink boringssl bssl binary for ease of use
        if [ -f "${BORINGSSL_DIR}/boringssl/build/bssl" ]; then
            echo "ln -sf ${BORINGSSL_DIR}/boringssl/build/bssl /usr/local/bin/bssl"
            ln -sf "${BORINGSSL_DIR}/boringssl/build/bssl" /usr/local/bin/bssl
            mkdir -p /opt/boringssl/bin
            echo "\cp -af ${BORINGSSL_DIR}/boringssl/build/bssl /opt/boringssl/bin/bssl"
            \cp -af "${BORINGSSL_DIR}/boringssl/build/bssl" /opt/boringssl/bin/bssl
            ls -lah /usr/local/bin/bssl
            ls -lah /opt/boringssl/bin/bssl
        fi
        unset TMPDIR
        boringsslinstallendtime=$(TZ=UTC date +%s.%N)
        BORINGSSLINSTALLTIME=$(echo "scale=2;$boringsslinstallendtime - $boringsslinstallstarttime"|bc )

        echo "" >> ${CENTMINLOGDIR}/centminmod_boringsslinstalltime_${DT}.log
        echo "BoringSSL Install Time: $BORINGSSLINSTALLTIME seconds" >> ${CENTMINLOGDIR}/centminmod_boringsslinstalltime_${DT}.log
        ls -lah ${CENTMINLOGDIR}/centminmod_boringsslinstalltime_${DT}.log
        popd 
    fi
}