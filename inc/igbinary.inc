function funct_igbinaryinstall {
    local DISABLESESSION=n igbinary_ext_dir igbinary_php_version
    if [[ "$PHP_INSTALL" = [yY] ]]; then
    # a PHP slot build skips axelsetup, which can remove or install axel: a slot add or
    # upgrade already ran it in php_upgrade_main, and phpslot ext does not need axel
    [[ -n "${CMM_PHP_SLOT:-}" ]] || axelsetup

if [ "$IGBINARY_INSTALL" == 'y' ]; then
if [ "$IGBINARYGIT" == 'y' ]; then
    cd $DIR_TMP || return $?

    igbinary_php_version=$("${CMM_PHP_CONFIG:-php-config}" --version) || return $?
    printf '%s\n' "$igbinary_php_version" | cut -d . -f1,2 | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
    PHPSEVEN_CHECKVER=$?
    echo $PHPSEVEN_CHECKVER

    if [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$PHPMUVER" = '7.4' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$PHPMUVER" = '7.3' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$PHPMUVER" = '7.2' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$PHPMUVER" = '7.1' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$PHPMUVER" = '7.0' || "$PHPMUVER" = 'NGDEBUG' || "$PHPSEVEN_CHECKVER" = '0' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '7.0' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '7.1' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '7.2' ]] || [[ "$INITIALINSTALL" = [yY] && "$(echo "$PHP_VERSION" | cut -d . -f1,2)" = '7.3' ]]; then

        IGBINARYSEVEN_LINK='https://github.com/igbinary/igbinary'
        # fallback mirror if official github is down, use gitlab mirror
        curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 $IGBINARYSEVEN_LINK | grep -qE '^HTTP/.* 200'
        IGBINARYSEVEN_CURLCHECK=$?
        if [[ "$IGBINARYSEVEN_CURLCHECK" != '0' ]]; then
            IGBINARYSEVEN_LINK='https://gitlab.com/centminmod-github-mirror/igbinary.git'
        fi

        # php7 igbinary https://github.com/igbinary/igbinary broken session serialization
        # disable it for now
        DISABLESESSION=y
        if [[ -d "igbinary-php" && -d "igbinary-php/.git" ]]; then       
            rm -rf igbinary-php || return $?
            git clone "$IGBINARYSEVEN_LINK" igbinary-php || return $?
        elif [[ -d "igbinary-php" && ! -d "igbinary-php/.git" ]]; then
            rm -rf igbinary-php || return $?
            git clone "$IGBINARYSEVEN_LINK" igbinary-php || return $?
        else
            rm -rf igbinary-php || return $?
            git clone "$IGBINARYSEVEN_LINK" igbinary-php || return $?
        fi
        echo
        echo "compiling igbinary PHP extension for PHP 7.x ..."
        
            export PHP_AUTOCONF=/usr/bin/autoconf
            export PHP_AUTOHEADER=/usr/bin/autoheader
        
        cd igbinary-php || return $?
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        if [[ "$CENTOS_SIX" -eq '6' ]]; then
            # PHP 7.3.0 + centos 6 issue https://community.centminmod.com/posts/69561/
            if [ ! -f /usr/bin/autoconf268 ]; then
                echo "yum -q -y install autoconf268"
                yum -q -y install autoconf268 || return $?
            fi
            if [ -f /usr/bin/autoconf268 ]; then
                export PHP_AUTOCONF=/usr/bin/autoconf268
                export PHP_AUTOHEADER=/usr/bin/autoheader268
            fi
            autoconf268 -V | head -n1
        fi
        autoconf -V | head -n1
        "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" -clean || return $?
        "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || return $?
        pwd
        CFLAGS="-fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --enable-igbinary --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || return $?
        make${MAKETHREADS} || return $?
        #make test
        make install || return $?
    else
        echo "Compiling igbinary..."
        if [ -s igbinary-igbinary-1.1.2-dev.tar.gz ]; then
            cecho "igbinary-igbinary-1.1.2-dev.tar.gz Archive found, skipping download..." $boldgreen
        else
            wget --progress=bar --no-check-certificate https://github.com/igbinary/igbinary/tarball/master -O igbinary-igbinary-1.1.2-dev.tar.gz --tries=3 || return $?
        fi
    
        tar -xzvf igbinary-igbinary-1.1.2-dev.tar.gz || return $?
        
            export PHP_AUTOCONF=/usr/bin/autoconf
            export PHP_AUTOHEADER=/usr/bin/autoheader
        
        cd ${DIR_TMP}/igbinary-igbinary-*/ || return $?
        if [[ "$INITIALINSTALL" != [yY] ]]; then
            make clean
        fi
        autoconf -V | head -n1
        "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" -clean || return $?
        "${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || return $?
        pwd
        CFLAGS="-fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --enable-igbinary --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || return $?
        make${MAKETHREADS} || return $?
        #make test
        make install || return $?
    fi # php 7 or not

else

    cd $DIR_TMP || return $?

    export PHP_AUTOCONF=/usr/bin/autoconf
    export PHP_AUTOHEADER=/usr/bin/autoheader

    echo "Compiling igbinary..."
    if [ -s igbinary-${IGBINARY_VERSION}.tgz ]; then
        cecho "igbinary-${IGBINARY_VERSION}.tgz Archive found, skipping download..." $boldgreen
    else
        download_cmd https://pecl.php.net/get/igbinary-${IGBINARY_VERSION}.tgz $WGETRETRY || return $?
    fi

tar -xzvf igbinary-${IGBINARY_VERSION}.tgz || return $?
cd ${DIR_TMP}/igbinary-${IGBINARY_VERSION}/ || return $?
if [[ "$INITIALINSTALL" != [yY] ]]; then
    make clean
fi
autoconf -V | head -n1
"${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" -clean || return $?
"${CMM_PHP_PREFIX:-/usr/local}/bin/phpize" || return $?
pwd
./configure CFLAGS="-O2 -g" --enable-igbinary --with-php-config="${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" || return $?
make${MAKETHREADS} || return $?
#make test
make install || return $?

fi

igbinary_ext_dir=$("${CMM_PHP_CONFIG:-php-config}" --extension-dir) || return $?
[[ "$igbinary_ext_dir" = /* && -s "$igbinary_ext_dir/igbinary.so" ]] || return 1

IGBSOCHECK=$(grep -Eq '^[[:space:]]*extension[[:space:]]*=[^;]*\bigbinary[.]so\b' "${CMM_PHP_INI:-/usr/local/lib/php.ini}"; echo $?)
IGBSOCHECKB=$(grep -Eq '^[[:space:]]*extension[[:space:]]*=[^;]*\bigbinary[.]so\b' "${CONFIGSCANDIR}/igbinary.ini" 2>/dev/null; echo $?)

# a PHP slot build removed the ini first, and phpslot reads the extension as built only from it
if [[ ( "$IGBSOCHECK" != '0' && "$IGBSOCHECKB" != '0' ) || -n "${CMM_PHP_SLOT:-}" ]]; then
if [[ -f "${CONFIGSCANDIR}/igbinary.ini" ]]; then
    printf '\nextension=igbinary.so\n' >> "${CONFIGSCANDIR}/igbinary.ini" || return $?
else
cat > "${CONFIGSCANDIR}/igbinary.ini" <<END || return $?

[igbinary]
extension=igbinary.so
;Use igbinary as session serializer
;session.serialize_handler=igbinary

;Enable or disable compacting of duplicate strings
igbinary.compact_strings=On

;Use igbinary as serializer in APC cache
;apc.serializer=igbinary
END
fi
fi
else
    # remove igbinary PHP support if IGBINARY_INSTALL=n
    rm -rf "${CONFIGSCANDIR}/igbinary.ini" || return $?
    "${CMM_PHP_PREFIX:-/usr/local}/sbin/php-fpm" -t ${CMM_PHPFPM_CONF:+-y "$CMM_PHPFPM_CONF"} || return $?
    php_fpm_apply reload || return $?
    return 0
fi # IGBINARY_INSTALL = y

APCSOCHECK=$(grep 'extension=apc.so' "${CONFIGSCANDIR}/apc.ini" >/dev/null 2>&1; echo $?)

if [[ "$APCSOCHECK" = '0' && -f "${CONFIGSCANDIR}/igbinary.ini" ]]; then
    sed -i 's/;apc.serializer=igbinary/apc.serializer=igbinary/g' "${CONFIGSCANDIR}/igbinary.ini" || return $?
fi

if [[ "$DISABLESESSION" = [yY] && -f "${CONFIGSCANDIR}/igbinary.ini" ]]; then
# php7 igbinary https://github.com/igbinary/igbinary broken session serialization
# disable it for now
    sed -i 's|^session.serialize_handler=igbinary|;session.serialize_handler=igbinary|' "${CONFIGSCANDIR}/igbinary.ini" || return $?
fi

    # if [[ "$PHPMUVER" = '8.0' || "$PHPVER_ID" -ge '80000' || "$PHPMUVER" = 'NGDEBUG' ]] && [ -f "${CONFIGSCANDIR}/igbinary.ini" ]; then
    #     # disable igbinary on PHP 8.0+ due to segfaulting
    #     cecho "PHP 8.0 detected removing incompatible ${CONFIGSCANDIR}/igbinary.ini due to segfaults" $boldyellow
    #     cecho "rm -f ${CONFIGSCANDIR}/igbinary.ini" $boldyellow
    #     rm -f ${CONFIGSCANDIR}/igbinary.ini
    #     echo
    # fi

"${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri igbinary >/dev/null || return $?
"${CMM_PHP_PREFIX:-/usr/local}/sbin/php-fpm" -t ${CMM_PHPFPM_CONF:+-y "$CMM_PHPFPM_CONF"} || return $?
php_fpm_apply reload || return $?
    fi # PHP_INSTALL=y
}
