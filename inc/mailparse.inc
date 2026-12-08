checkphpextmailparse() {
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        MAILPARSE_PHPVER=$(php-config --version | cut -d . -f1,2)
    else
        MAILPARSE_PHPVER=$(echo $PHP_VERSION | cut -d . -f1,2)
    fi
    echo "$MAILPARSE_PHPVER" | egrep -w '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4'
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

# The mailparse source could not be fetched or unpacked: skip mailparse and carry on
# with the other PHP extensions.
mailparse_source_failed() {
    cecho "mailparse ${MAILPARSEPHP_VER} source download or unpack failed: skipping the mailparse PHP extension" $boldyellow
    # an earlier build's ini would have PHP load a mailparse.so this PHP does not have
    # (a major upgrade moves the extension dir)
    if [[ -f "${CONFIGSCANDIR}/mailparse.ini" && ! -s "$(/usr/local/bin/php-config --extension-dir 2>/dev/null)/mailparse.so" ]]; then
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
            checkphpextmailparse || { mailparse_source_failed; return $?; }

            if [[ "$INITIALINSTALL" != [yY] ]]; then
                MAILPARSE_PHPVER=$(php-config --version | cut -d . -f1,2)
            else
                MAILPARSE_PHPVER=$(echo $PHP_VERSION | cut -d . -f1,2)
            fi
            echo "$MAILPARSE_PHPVER" | egrep -w '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4'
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
            /usr/local/bin/phpize
            CFLAGS="${COMPILER_CFLAGS} -fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --with-php-config=/usr/local/bin/php-config
            make${MAKETHREADS}
            make install

            #######################################################
            # check if mailparse.so exists in php.ini

            MAILPARSESOCHECK=$(grep 'extension=mailparse.so' /usr/local/lib/php.ini >/dev/null 2>&1; echo $?)
            MAILPARSESOCHECKB=$(grep 'extension=mailparse.so' "${CONFIGSCANDIR}/mailparse.ini" >/dev/null 2>&1; echo $?)

            if [[ "$MAILPARSESOCHECK" = '1' || "$MAILPARSESOCHECKB" = '1' ]]; then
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