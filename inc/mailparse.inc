checkphpextmailparse() {
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        MAILPARSE_PHPVER=$("${CMM_PHP_CONFIG:-php-config}" --version | cut -d . -f1,2)
    else
        MAILPARSE_PHPVER=$(echo $PHP_VERSION | cut -d . -f1,2)
    fi
    echo "$MAILPARSE_PHPVER" | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
    PHPSEVEN_CHECKVER=$?
    echo "checkphpextmailparse $PHPSEVEN_CHECKVER"

    # mailparse 3.0.0 only works with PHP 7.0 branch
    # so use 2.1.6 if not PHP 7.0 branch
    if [[ "$PHPSEVEN_CHECKVER" = '0' ]]; then
        # pick by the PHP being built, PHPMVER is the PHP_VERSION default and not a menu 5 target
        if [[ "$MAILPARSE_PHPVER" != 7.[0-3] ]]; then
            MAILPARSEPHP_VER="$MAILPARSEPHPSEVENFOUR_COMPATVER"
        else
            MAILPARSEPHP_VER="$MAILPARSEPHP_COMPATVER"
        fi
        PHPEXT_MAILPARSELINKFILE="mailparse-${MAILPARSEPHP_VER}.tgz"
        PHPEXT_MAILPARSELINK="https://pecl.php.net/get/${PHPEXT_MAILPARSELINKFILE}"
        PHPEXT_MAILPARSELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mailparse/${PHPEXT_MAILPARSELINKFILE}"
    fi

    cecho "Check for php extensions" $boldyellow
    echo "MAILPARSEPHP_VER=$MAILPARSEPHP_VER"
    # a valid cached tarball is kept (mailparseinstall unpacks it when its source dir is
    # missing); an empty or truncated one, which an interrupted download leaves, is replaced
    if [[ -s "$DIR_TMP/${PHPEXT_MAILPARSELINKFILE}" ]] && tar -tzf "$DIR_TMP/${PHPEXT_MAILPARSELINKFILE}" >/dev/null 2>&1; then
        echo "$DIR_TMP/${PHPEXT_MAILPARSELINKFILE} found"
    else
        mailparsephpexttarball || return $?
    fi
    echo
}

# The mailparse source could not be fetched or unpacked: a PHP slot build stops (rc 1);
# the main PHP skips mailparse and carries on with its other extensions (rc 0).
mailparse_source_failed() {
    if [[ -n "${CMM_PHP_SLOT:-}" ]]; then
        echo "PHP slot $CMM_PHP_SLOT: mailparse ${MAILPARSEPHP_VER} source download or unpack failed"
        return 1
    fi
    cecho "mailparse ${MAILPARSEPHP_VER} source download or unpack failed: skipping the mailparse PHP extension" $boldyellow
    # an earlier build's ini would have PHP load a mailparse.so this PHP does not have
    # (a major upgrade moves the extension dir)
    if [[ -f "${CONFIGSCANDIR}/mailparse.ini" && ! -s "$(php_extension_dir)/mailparse.so" ]]; then
        echo "removing ${CONFIGSCANDIR}/mailparse.ini: mailparse.so is not in this PHP's extension dir"
        rm -f "${CONFIGSCANDIR}/mailparse.ini"
    fi
    return 0
}

mailparseinstall() {
    if [[ "$PHP_INSTALL" = [yY] ]]; then
        if [[ "$PHPMAILPARSE" = [yY] ]]; then

            # set extra cflags fro devtoolset-7 and devtoolset-8 compatibility
            check_devtoolset_php
            enable_devtoolset "$CLANG_PHP" || return 1
            # PIE builds from GitHub, so only fetch the PECL tarball when PIE is off or falls back
            [[ "$PHP_PIE_INSTALL" = [yY] ]] || checkphpextmailparse || { mailparse_source_failed; return $?; }
            if [[ "$INITIALINSTALL" != [yY] ]]; then
                MAILPARSE_PHPVER=$("${CMM_PHP_CONFIG:-php-config}" --version | cut -d . -f1,2)
            else
                MAILPARSE_PHPVER=$(echo $PHP_VERSION | cut -d . -f1,2)
            fi
            echo "$MAILPARSE_PHPVER" | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
            PHPSEVEN_CHECKVER=$?
            echo "mailparseinstall $PHPSEVEN_CHECKVER"

            # mailparse 3.0.0 only works with PHP 7.0 branch
            # so use 2.1.6 if not PHP 7.0 branch
            if [[ "$PHPSEVEN_CHECKVER" = '0' ]]; then
                # pick by the PHP being built, PHPMVER is the PHP_VERSION default and not a menu 5 target
                if [[ "$MAILPARSE_PHPVER" != 7.[0-3] ]]; then
                    MAILPARSEPHP_VER="$MAILPARSEPHPSEVENFOUR_COMPATVER"
                else
                    MAILPARSEPHP_VER="$MAILPARSEPHP_COMPATVER"
                fi
                PHPEXT_MAILPARSELINKFILE="mailparse-${MAILPARSEPHP_VER}.tgz"
                PHPEXT_MAILPARSELINK="https://pecl.php.net/get/${PHPEXT_MAILPARSELINKFILE}"
                PHPEXT_MAILPARSELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mailparse/${PHPEXT_MAILPARSELINKFILE}"
            fi
            echo "*************************************************"
            cecho "* Installing mailparse $MAILPARSEPHP_VER PHP Extension" $boldgreen
            echo "*************************************************"
            echo
            echo "mailparseinstall MAILPARSEPHP_VER=$MAILPARSEPHP_VER"

            if [[ "$PHP_PIE_INSTALL" = [yY] ]] && php_pie_install mailparse "pecl/mailparse:${MAILPARSEPHP_VER}" \
                "CFLAGS=${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" "CPPFLAGS=-D_FORTIFY_SOURCE=2" "CXXFLAGS=-fPIC -O2" "LDFLAGS=-Wl,-z,relro,-z,now -pie" --; then
                :
            else
            if [[ "$PHP_PIE_INSTALL" = [yY] ]]; then
                checkphpextmailparse || { mailparse_source_failed; return $?; }
            fi
            pwd
            echo "cd $DIR_TMP"
            cd $DIR_TMP
            if [[ "$PHPSEVENTHREE_MAILPARSE" != [yY] ]]; then
                if [ ! -d "$DIR_TMP/mailparse-${MAILPARSEPHP_VER}" ]; then
                    tar xzf ${PHPEXT_MAILPARSELINKFILE}
                fi
                cd mailparse-${MAILPARSEPHP_VER} || { mailparse_source_failed; return $?; }
                if [[ "$INITIALINSTALL" != [yY] ]]; then
                    make clean
                fi
            else
                cd mailparse-git || { mailparse_source_failed; return $?; }
            fi
            # a PHP slot build stops at the first failed step; the main PHP carries on as before
            "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
            CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
            make${MAKETHREADS} || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
            make install || [[ -z "${CMM_PHP_SLOT:-}" ]] || return 1
            fi
            if [[ -n "${CMM_PHP_SLOT:-}" && ! -s "$(php_extension_dir)/mailparse.so" ]]; then
                echo "PHP slot $CMM_PHP_SLOT: mailparse.so is not in $(php_extension_dir)"
                return 1
            fi

            #######################################################
            # check if mailparse.so exists in php.ini

            MAILPARSESOCHECK=$(grep 'extension=mailparse.so' "${CMM_PHP_INI:-/usr/local/lib/php.ini}" >/dev/null 2>&1; echo $?)
            MAILPARSESOCHECKB=$(grep 'extension=mailparse.so' "${CONFIGSCANDIR}/mailparse.ini" >/dev/null 2>&1; echo $?)

            # a PHP slot build removed the ini first, and phpslot reads the extension as built only from it
            if [[ "$MAILPARSESOCHECK" = '1' || "$MAILPARSESOCHECKB" = '1' || -n "${CMM_PHP_SLOT:-}" ]]; then
                echo -e "\nCopying mailparse.ini > ${CONFIGSCANDIR}/mailparse.ini\n"
                echo "extension=mailparse.so" > ${CONFIGSCANDIR}/mailparse.ini
            fi #check if mailparse.so exists in php.ini

            # cmservice php-fpm restart
            echo "*************************************************"
            cecho "* mailparse PHP installed" $boldgreen
            echo "*************************************************"

        fi
    fi # PHP_INSTALL=y
}