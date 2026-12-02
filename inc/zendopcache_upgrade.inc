###############
opprotect() {

######################################################
# Randomize ${N}_opcache.php filename

## grab newer custom written htpasswd.sh as well
gethtpasswdsh

  if [[ "$(hostname -f 2>&1 | grep -w 'Unknown host')" || "$(hostname -f 2>&1 | grep -w 'service not known')" ]]; then
    hname=$(hostname)
  else
    hname=$(hostname -f)
  fi
OPSALT=$(/usr/bin/openssl rand -base64 11 | tr -dc 'a-zA-Z0-9')
OPUSER=$(echo "opadmin${OPSALT}")
OPPASS=$(/usr/bin/openssl rand -base64 23 | tr -dc 'a-zA-Z0-9')

  echo ""
  cecho "Creating htpasswd_opcache user/pass..." $boldyellow
  echo "/usr/local/nginx/conf/htpasswd.sh create /usr/local/nginx/conf/htpasswd_opcache $OPUSER $OPPASS"
  # if [ ! -f /usr/local/nginx/conf/htpasswd_opcache ]; then
  #   touch /usr/local/nginx/conf/htpasswd_opcache
  # fi
  /usr/local/nginx/conf/htpasswd.sh create /usr/local/nginx/conf/htpasswd_opcache $OPUSER $OPPASS
  OPDETAILS=$(cat /usr/local/nginx/conf/htpasswd_opcache)

  echo ""
  cecho "Insert Username/Password into /usr/local/nginx/html/${N}_opcache.php file itself" $boldyellow
  sed -i "s|OPCACHEUSERNAME|$OPUSER|" /usr/local/nginx/html/${N}_opcache.php
  sed -i "s|OPCACHEPASSWORD|$OPPASS|" /usr/local/nginx/html/${N}_opcache.php

  echo ""
  cecho "Create include file /usr/local/nginx/conf/include_opcache.conf" $boldyellow
  echo ""

cat > "/usr/local/nginx/conf/include_opcache.conf" <<EOF
            location ~ ^/(${N}_opcache.php) {
    include /usr/local/nginx/conf/php.conf;
  auth_basic "Password Protected";
  auth_basic_user_file /usr/local/nginx/conf/htpasswd_opcache;
            }
EOF

  cat /usr/local/nginx/conf/include_opcache.conf

echo ""
cecho "Setup virtual.conf" $boldyellow
cecho "Adding /usr/local/nginx/conf/include_opcache.conf include entry" $boldyellow

CHECKCOPINFO=$(grep include_opcache.conf /usr/local/nginx/conf/conf.d/virtual.conf)

if [[ -z "$CHECKCOPINFO" ]]; then
  sed -i '/include \/usr\/local\/nginx\/conf\/staticfiles.conf;/a \include \/usr\/local\/nginx\/conf\/include_opcache.conf;' /usr/local/nginx/conf/conf.d/virtual.conf
fi

if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
  CHECKCOPINFO_PMA=$(grep include_opcache.conf /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf)

  if [[ -z "$CHECKCOPINFO_PMA" ]]; then
    sed -i '/include \/usr\/local\/nginx\/conf\/staticfiles.conf;/a \include \/usr\/local\/nginx\/conf\/include_opcache.conf;' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
  fi
fi

echo ""
# a fresh install gets here before nginx is started; a stopped nginx reads the
# include when it starts. Only pgrep's "no match" (exit 1) means stopped
pgrep -x nginx >/dev/null 2>&1
if [ $? -ne 1 ]; then
  cmservice nginx reload
fi

  touch ${CENTMINLOGDIR}/zendopcache_passfile.txt
  chmod 600 ${CENTMINLOGDIR}/zendopcache_passfile.txt
  echo "" > ${CENTMINLOGDIR}/zendopcache_passfile.txt
  cecho "-------------------------------------------------------" $boldyellow >> ${CENTMINLOGDIR}/zendopcache_passfile.txt
  cecho "File Location: /usr/local/nginx/html/${N}_opcache.php" $boldgreen >> ${CENTMINLOGDIR}/zendopcache_passfile.txt
  cecho "Password protected ${hname}/${N}_opcache.php" $boldgreen >> ${CENTMINLOGDIR}/zendopcache_passfile.txt
  cecho "-------------------------------------------------------" $boldyellow >> ${CENTMINLOGDIR}/zendopcache_passfile.txt
  cecho "Username: $OPUSER" $boldgreen >> ${CENTMINLOGDIR}/zendopcache_passfile.txt
  cecho "Password: $OPPASS" $boldgreen >> ${CENTMINLOGDIR}/zendopcache_passfile.txt
  cecho "-------------------------------------------------------" $boldyellow >> ${CENTMINLOGDIR}/zendopcache_passfile.txt
  echo "" >> ${CENTMINLOGDIR}/zendopcache_passfile.txt
}
###############

#################
zopcacheupgrade() {
  if [[ "$PHP_INSTALL" = [yY] ]]; then
if [[ "$PHPMUVER" > 5.5 ]]; then
  echo ""
  echo "-----------------------------------------------------------------------------------------"
  cecho "Detected PHP $PHPMUVER branch." $boldyellow
  echo "You can compile Zend OPcache (Zend Optimizer Plus+) support"
  echo "as an alternative to using APC Cache or Xcache cache."
  echo "But Zend OPcache only provides PHP opcode cache and"
  echo "DOESN'T do data caching, so if your web apps such as Wordpress,"
  echo "Drupal or vBulletin require data caching to APC or Xcache,"
  echo "it won't work with Zend OPcache."
  echo ""
  # echo "If you have imagick or memcache/memcached PHP extensions"
  # echo "installed, you will have to use menu option #10 or #15 to"
  # echo "reinstall after upgrading to PHP 5.5.0 with Zend OPcache."
  echo "-----------------------------------------------------------------------------------------"
  if [[ "$UALL" = 'y' || "$CLI_PHP_VER" ]]; then
    zendopcacheon='y'  
  else
    read -ep "Do you want to use Zend OPcache [y/n] ? " -i y zendopcacheon
  fi
  echo ""

if [[ "$zendopcacheon" = 'yy' || "$zendopcacheon" = 'yY' || "$zendopcacheon" = 'Yy' || "$zendopcacheon" = 'YY' ]]; then
  # account for common typos
  zendopcacheon='y'
fi

if [[ "$zendopcacheon" = [nN] ]]; then
  if [ -f ${CONFIGSCANDIR}/zendopcache.ini ]; then
    rm -rf ${CONFIGSCANDIR}/zendopcache.ini
  fi
else
  # default to yes for Zend Opcache install if input is not n or N for no
  zendopcacheon='y'
fi

if [[ "$zendopcacheon" = [yY] ]]; then

  # only remove existing ini when major PHP upgrade version differs
    # from existing installed PHP version
  if [[ "$PHPMUVER" != "$PHPCURRENTVER" ]]; then


    if [ -f ${CONFIGSCANDIR}/igbinary.ini ]; then
      sed -i 's/apc.serializer=igbinary/;apc.serializer=igbinary/g' ${CONFIGSCANDIR}/igbinary.ini
    fi
  
    if [ -f ${CONFIGSCANDIR}/memcache.ini ]; then
      rm -rf ${CONFIGSCANDIR}/memcache.ini
    fi
  
    if [ -f ${CONFIGSCANDIR}/memcached.ini ]; then
      rm -rf ${CONFIGSCANDIR}/memcached.ini
    fi
  
    if [ -f ${CONFIGSCANDIR}/imagick.ini ]; then
      rm -rf ${CONFIGSCANDIR}/imagick.ini
    fi
  
    if [ -f ${CONFIGSCANDIR}/igbinary.ini ]; then
      rm -rf ${CONFIGSCANDIR}/igbinary.ini
    fi
  
    if [ -f ${CONFIGSCANDIR}/zendopcache.ini ]; then
      # save zend opcache memory allocation size
      # to be transplanted back into newly created
      # zendopcache.ini
      ZENDOPCACHE_EXISTMEMSIZE=$(awk -F "=" '/opcache.memory_consumption/ {print $2}' ${CONFIGSCANDIR}/zendopcache.ini)
      rm -rf ${CONFIGSCANDIR}/zendopcache.ini
    fi

  fi # PHPMUVER != PHPCURRENTVER

    if [ -f ${CONFIGSCANDIR}/apc.ini ]; then
      rm -rf ${CONFIGSCANDIR}/apc.ini
    fi

    if [ -f ${CONFIGSCANDIR}/xcache.ini ]; then
      rm -rf ${CONFIGSCANDIR}/xcache.ini
    fi
  

  DETECTXCACHE=n
  DETECTAPC=n
    

######################################################
# Randomize ${N}_opcache.php filename

# PHP slot builds manage only zendopcache.ini in their own scan dir: the OPcache
# dashboard below belongs to the primary PHP
if [[ -z "${CMM_PHP_SLOT:-}" ]]; then
## grab newer custom written htpasswd.sh as well
gethtpasswdsh

  if [[ "$(hostname -f 2>&1 | grep -w 'Unknown host')" || "$(hostname -f 2>&1 | grep -w 'service not known')" ]]; then
    hname=$(hostname)
  else
    hname=$(hostname -f)
  fi
OPSALT=$(/usr/bin/openssl rand -base64 11 | tr -dc 'a-zA-Z0-9')
OPUSER=$(echo "opadmin${OPSALT}")
OPPASS=$(/usr/bin/openssl rand -base64 23 | tr -dc 'a-zA-Z0-9')

N=$(od -vAn -N8 -tx < /dev/urandom | sed -e 's/\s//g')
if [[ -f /usr/local/nginx/html/opcache.php ]]; then
  mv /usr/local/nginx/html/opcache.php /usr/local/nginx/html/${N}_opcache.php
  chown nginx:nginx /usr/local/nginx/html/${N}_opcache.php
  opprotect
  OLD_OPCACHEPHP=n
elif [[ -z "$(ls /usr/local/nginx/html/ | grep opcache.php)" ]]; then
  cp $CUR_DIR/config/zendopcache/opcache.php /usr/local/nginx/html/${N}_opcache.php
  chown nginx:nginx /usr/local/nginx/html/${N}_opcache.php
  opprotect
  OLD_OPCACHEPHP=n
elif [[ "$(ls /usr/local/nginx/html/ | grep opcache.php)" ]]; then
  # rm -rf /usr/local/nginx/html/*_opcache.php
  # cp $CUR_DIR/config/zendopcache/opcache.php /usr/local/nginx/html/${N}_opcache.php
  # chown nginx:nginx /usr/local/nginx/html/${N}_opcache.php
  # opprotect
  for f in $(ls -rt /usr/local/nginx/html/ | grep opcache.php | sed '1{/opcache.php/d;}'); 
    do 
      echo "removing duplicate _opcache.php files"
    echo "rm -rf /usr/local/nginx/html/$f";
    rm -rf /usr/local/nginx/html/$f
    OLD_OPCACHEPHP=y
  done
fi
fi # end of the PHP slot skip
######################################################

  PHPEXTDIRD=$(php_extension_dir)

  #replace 'zend_extension=opcache.so' "zend_extension=${PHPEXTDIRD}/opcache.so" -- "$CUR_DIR/config/zendopcache/zendopcache-min.ini"

  #replace 'zend_extension=opcache.so' "zend_extension=${PHPEXTDIRD}/opcache.so" -- "$CUR_DIR/config/zendopcache/zendopcache.ini"

  # PHP 8.5+ has opcache built-in, comment out zend_extension line
  if [[ "$PHPMUVER" = '8.5' || "$PHPMUVER" = '8.6' ]]; then
    if [ -f ${CONFIGSCANDIR}/zendopcache.ini ]; then
      echo -e "PHP 8.5+ detected: commenting out zend_extension (opcache is built-in)\n"
      sed -i 's|^zend_extension=.*opcache.*|;zend_extension=opcache.so|' ${CONFIGSCANDIR}/zendopcache.ini
    fi
  fi

fi # zendopcacheon

fi

if [[ "$zendopcacheon" = [yY] ]]; then
#######################################################
# check if opcache.so exists in ${CONFIGSCANDIR}/zendopcache.ini

ZOPLUSSOCHECK=$(grep 'opcache.so' ${CONFIGSCANDIR}/zendopcache.ini)

# a new PHP slot has no zendopcache.ini to carry over: start from the primary PHP's size
# rather than the 40/80 MB template default, which the interned strings buffer fills
if [[ -n "${CMM_PHP_SLOT:-}" && -z "$ZENDOPCACHE_EXISTMEMSIZE" && -f /etc/centminmod/php.d/zendopcache.ini ]]; then
  # spaces around = are valid ini; the last setting PHP reads wins, zz-*.ini overrides included
  ZENDOPCACHE_EXISTMEMSIZE=$(awk -F '=' '{ k = $1; gsub(/[[:space:]]/, "", k) } k == "opcache.memory_consumption" { v = $2; gsub(/[[:space:]]/, "", v); m = v + 0 } END { if (m) print m }' /etc/centminmod/php.d/*.ini)
  [[ "$ZENDOPCACHE_EXISTMEMSIZE" =~ ^[1-9][0-9]*$ ]] || ZENDOPCACHE_EXISTMEMSIZE=''
fi

if [[ -z "$ZOPLUSSOCHECK" ]]; then

  echo

  if [[ "$lesszendopcachemem" = [yY] ]]; then

  echo $lesszendopcachemem

  echo -e "\nCopying zendopcache-min.ini > ${CONFIGSCANDIR}/zendopcache.ini\n"
  cat $CUR_DIR/config/zendopcache/zendopcache-min.ini > ${CONFIGSCANDIR}/zendopcache.ini

  # transfer existing memory allocation value to newly created
  # zendopcache.ini
  if [[ -z "$ZENDOPCACHE_EXISTMEMSIZE" ]]; then
    ZENDOPCACHE_EXISTMEMSIZE='40'
  fi
  sed -i "s|^opcache.memory_consumption=.*|opcache.memory_consumption=$ZENDOPCACHE_EXISTMEMSIZE|" ${CONFIGSCANDIR}/zendopcache.ini

else

  echo $lesszendopcachemem

  echo -e "\nCopying zendopcache.ini > ${CONFIGSCANDIR}/zendopcache.ini\n"
  cat $CUR_DIR/config/zendopcache/zendopcache.ini > ${CONFIGSCANDIR}/zendopcache.ini

  # transfer existing memory allocation value to newly created
  # zendopcache.ini
  if [[ -z "$ZENDOPCACHE_EXISTMEMSIZE" ]]; then
    ZENDOPCACHE_EXISTMEMSIZE='80'
  fi  
  sed -i "s|^opcache.memory_consumption=.*|opcache.memory_consumption=$ZENDOPCACHE_EXISTMEMSIZE|" ${CONFIGSCANDIR}/zendopcache.ini


fi # lesszendopcachemem

# PHP 8.5+ has opcache built-in, comment out zend_extension line (after either template copy)
if [[ "$PHPMUVER" = '8.5' || "$PHPMUVER" = '8.6' ]]; then
  if [ -f ${CONFIGSCANDIR}/zendopcache.ini ]; then
    if grep -q '^zend_extension=.*opcache' ${CONFIGSCANDIR}/zendopcache.ini 2>/dev/null; then
      echo -e "PHP 8.5+ detected: commenting out zend_extension (opcache is built-in)\n"
      sed -i 's|^zend_extension=.*opcache.*|;zend_extension=opcache.so|' ${CONFIGSCANDIR}/zendopcache.ini
    fi
  fi
fi

  # PHP 7.2 and older carve interned strings and their hash table out of
  # opcache.memory_consumption, so a template interned_strings_buffer=64 with
  # a smaller transferred memory size fails with cannot allocate buffer for
  # interned strings. Cap it at a quarter of opcache.memory_consumption.
  # PHP slots get the same cap on every branch: newer PHP takes the buffer out of the
  # same memory, and on AL8 a PHP 7.4 slot with 80 MB and a 64 MB buffer had none left
  # for scripts
  if [[ -n "${CMM_PHP_SLOT:-}" || "$PHPMUVER" = 5.* || "$PHPMUVER" = '7.0' || "$PHPMUVER" = '7.1' || "$PHPMUVER" = '7.2' ]] && [[ "$ZENDOPCACHE_EXISTMEMSIZE" =~ ^[0-9]+$ ]]; then
    ZENDOPCACHE_ISB=$(awk -F '=' '/^opcache.interned_strings_buffer=/ {print $2}' ${CONFIGSCANDIR}/zendopcache.ini)
    ZENDOPCACHE_ISB_MAX=$((ZENDOPCACHE_EXISTMEMSIZE / 4))
    if [[ "$ZENDOPCACHE_ISB" =~ ^[0-9]+$ && "$ZENDOPCACHE_ISB" -gt "$ZENDOPCACHE_ISB_MAX" ]]; then
      echo -e "PHP $PHPMUVER: capping opcache.interned_strings_buffer $ZENDOPCACHE_ISB -> $ZENDOPCACHE_ISB_MAX for opcache.memory_consumption=$ZENDOPCACHE_EXISTMEMSIZE\n"
      sed -i "s|^opcache.interned_strings_buffer=.*|opcache.interned_strings_buffer=$ZENDOPCACHE_ISB_MAX|" ${CONFIGSCANDIR}/zendopcache.ini
    fi
  fi

fi # check if opcache.so exists in zendopcache.ini

# an existing PHP slot keeps its zendopcache.ini, which needs the same cap: read both
# sizes from that file
if [[ -n "${CMM_PHP_SLOT:-}" && -n "$ZOPLUSSOCHECK" && -f ${CONFIGSCANDIR}/zendopcache.ini ]]; then
  ZENDOPCACHE_SLOTMEM=$(awk -F '=' '{ k = $1; gsub(/[[:space:]]/, "", k) } k == "opcache.memory_consumption" { v = $2 + 0 } END { print v + 0 }' ${CONFIGSCANDIR}/zendopcache.ini)
  ZENDOPCACHE_ISB=$(awk -F '=' '{ k = $1; gsub(/[[:space:]]/, "", k) } k == "opcache.interned_strings_buffer" { v = $2 + 0 } END { print v + 0 }' ${CONFIGSCANDIR}/zendopcache.ini)
  ZENDOPCACHE_ISB_MAX=$((ZENDOPCACHE_SLOTMEM / 4))
  if [[ "$ZENDOPCACHE_SLOTMEM" -gt 0 && "$ZENDOPCACHE_ISB" -gt "$ZENDOPCACHE_ISB_MAX" ]]; then
    echo -e "PHP slot $CMM_PHP_SLOT: capping opcache.interned_strings_buffer $ZENDOPCACHE_ISB -> $ZENDOPCACHE_ISB_MAX for opcache.memory_consumption=$ZENDOPCACHE_SLOTMEM\n"
    sed -i -E "s|^opcache\.interned_strings_buffer[[:space:]]*=.*|opcache.interned_strings_buffer=$ZENDOPCACHE_ISB_MAX|" ${CONFIGSCANDIR}/zendopcache.ini
  fi
fi

    # cmservice php-fpm restart
    echo "*************************************************"
    cecho "* Zend Optimizer Plus OPcache configured" $boldgreen
    echo "*************************************************"

fi # $PHPMUVER = 5.5
  fi # PHP_INSTALL=y
}


#################
zendopcacheextfix() {

if [[ "$zendopcacheon" = [yY] ]]; then

  if [[ ! -f ${CONFIGSCANDIR}/igbinary.ini ]]; then
    #funct_igbinaryinstall
    echo "will need to reinstall memcached extensions if needed"
  fi

fi

}