# PHP-FPM version slots: extra PHP versions beside the primary PHP, built by the
# same source compile as centmin.sh menu 5 and run as their own PHP-FPM service.
#
#   centmin-cli.sh phpslot add X.Y.Z                build a new slot
#   centmin-cli.sh phpslot upgrade X.Y.Z            rebuild an existing slot
#   centmin-cli.sh phpslot list                     show slots and their state
#   centmin-cli.sh phpslot remove XY                remove a slot no site uses
#   centmin-cli.sh phpslot switch DOMAIN XY|primary move a site to a slot or back
#   centmin-cli.sh phpslot sync                     regenerate the slot nginx includes
#   centmin-cli.sh phpslot ext XY [add|remove EXT]  show or change a slot's PECL extensions
#
# Slot XY (PHP X.Y) lives in /usr/local/phpXY with its own ini scan dir
# /etc/centminmod/phpXY.d and runs as phpXY-fpm.service on 127.0.0.1:90XY.
# The build is a child `centmin-cli.sh phpupgrade X.Y.Z` run with CMM_PHP_SLOT=XY:
# the hooks in inc/php_upgrade.inc, inc/php_configure.inc and the other PHP build
# files call the php_slot_* functions below and skip what belongs to the primary.
# A slot's PECL extensions are built by the menu 5 installers pointed at the slot
# (php_slot_extensions); `phpslot ext` runs the same child with CMM_PHP_SLOT_EXTONLY set,
# which rebuilds only the extensions (ext add) or takes one out without a rebuild (ext remove).

PHP_SLOT_REG_DIR=/etc/centminmod/php-slots
PHP_SLOT_LOCK=/run/centminmod-phpslot.lock
PHP_SLOT_NGINX=/usr/local/nginx/conf
PHP_SLOT_WPTOOLS=/root/tools
PHP_SLOT_BRANCHES='72 73 74 80 81 82 83 84 85 86'
# signals php_slot_build handles, and that its rollback and commit step ignore
PHP_SLOT_SIGS='INT TERM HUP TSTP QUIT'
# PECL extensions phpslot can build into a slot, in build order: igbinary comes before
# redis, which can use it. Each is <name>.so, loaded by <name>.ini in the slot's scan dir
# (ioncube.ini loads the ionCube loader, copied to ioncube.so, with zend_extension).
# imap is the PECL build for PHP 8.4+; PHP 8.3 and older build it in with PHPIMAP=y
PHP_SLOT_EXTS='igbinary redis memcache memcached imagick mailparse imap timezonedb mongodb swoole zopfli brotli lz4 lzf zstd mcrypt ioncube'

php_slot_msg() {
  cecho "phpslot: $*" $boldgreen
}

php_slot_fail() {
  cecho "phpslot: $*" $boldyellow >&2
  return 1
}

# two-digit slot ID from a PHP version: 7.4.33 -> 74
php_slot_branch() {
  [[ "$1" =~ ^([78])\.([0-9])\.[0-9]+$ ]] || return 1
  printf '%s%s\n' "${BASH_REMATCH[1]}" "${BASH_REMATCH[2]}"
}

# every slot path comes from a validated two-digit ID, never from the environment
php_slot_paths() {
  [[ "$1" =~ ^[0-9]{2}$ ]] || return 1
  slot_xy=$1
  slot_prefix=/usr/local/php$1
  slot_scandir=/etc/centminmod/php$1.d
  slot_conf=$slot_prefix/etc/php-fpm.conf
  slot_ini=$slot_prefix/lib/php.ini
  slot_unit=php$1-fpm
  slot_unitfile=/etc/systemd/system/php$1-fpm.service
  slot_logrotate=/etc/logrotate.d/php$1-fpm
  slot_logdir=/var/log/php$1-fpm
  slot_pid=/run/php$1-fpm/php-fpm.pid
  slot_port=90$1
  slot_reg=$PHP_SLOT_REG_DIR/$1.conf
}

# a phpXY-fpm.service that phpslot wrote: its Description line names the slot
php_slot_unit_ours() {
  [[ -f "$slot_unitfile" ]] && grep -qE "^Description=PHP [78]\.[0-9] FastCGI Process Manager \(Centmin Mod PHP slot $slot_xy\)$" "$slot_unitfile"
}

# a logrotate file phpslot may write or delete: absent, or one for this slot's log dir
php_slot_logrotate_ours() {
  [[ ! -e "$slot_logrotate" ]] || [[ "$(head -1 "$slot_logrotate")" = "$slot_logdir/*.log {" ]]
}

# slot ports as an extended regex alternation: 9072|9073|...
php_slot_port_re() {
  local b re=''
  for b in $PHP_SLOT_BRANCHES; do re+="${re:+|}90$b"; done
  printf '%s\n' "$re"
}

# lowest slot branch each OS can build (EL9/EL10 ship OpenSSL 3, which PHP 7.2/7.3 cannot use)
php_slot_min_branch() {
  if [[ "$CENTOS_EIGHT" = 8 ]]; then
    echo 72
  elif [[ "$CENTOS_NINE" = 9 || "$CENTOS_TEN" = 10 ]]; then
    echo 74
  else
    return 1
  fi
}

php_slot_usage() {
  echo "Usage: $0 phpslot add X.Y.Z | upgrade X.Y.Z | list | remove XY | switch DOMAIN XY|primary | sync | ext XY [add|remove EXT]"
  echo "  add      build PHP X.Y.Z as slot XY in /usr/local/phpXY, served on 127.0.0.1:90XY"
  echo "  upgrade  rebuild an existing slot and its PECL extensions with an X.Y.Z of its branch"
  echo "  list     show every PHP slot and its state"
  echo "  remove   stop and delete slot XY; its php.ini, scan dir and php-fpm.conf are archived first"
  echo "  switch   serve DOMAIN's PHP from slot XY, or from the primary PHP again"
  echo "  sync     regenerate phpXY.conf, phpXY-wpsc.conf and phpXY-rediscache.conf from php.conf"
  echo "  ext      show slot XY's PECL extensions, rebuild them with one added (add), or drop one (remove):"
  echo "           $PHP_SLOT_EXTS"
}

# fastcgi_pass directives in an nginx file, inline ones in a location block too
php_slot_pass_count() {
  sed -E 's/(^|[[:space:]])#.*//' "$1" | grep -oE '(^|[;{}[:space:]])fastcgi_pass[[:space:]]' | wc -l
}

# copy one nginx PHP include for a slot: only its single fastcgi_pass changes
php_slot_clone() {
  local src=$1 dst=$2 port=$3 tmp
  if [[ "$(php_slot_pass_count "$src")" -ne 1 ]] ||
     ! grep -qE '^[[:space:]]*fastcgi_pass[[:space:]]+(dft_php|127\.0\.0\.1:9000|unix:[^;[:space:]]+)[[:space:]]*;' "$src"; then
    php_slot_fail "$src has a customised fastcgi_pass, so it cannot be copied for a PHP slot"
    return 1
  fi
  if [[ -f "$dst" ]] && ! head -1 "$dst" | grep -q '^# generated by centmin-cli.sh phpslot'; then
    php_slot_fail "$dst exists and was not made by phpslot: move it aside so phpslot can manage it"
    return 1
  fi
  tmp=$(mktemp "$dst.XXXXXX") || return 1
  {
    echo "# generated by centmin-cli.sh phpslot from $src: PHP slot backend 127.0.0.1:$port"
    sed -E "s#^([[:space:]]*fastcgi_pass[[:space:]]+)(dft_php|127\.0\.0\.1:9000|unix:[^;[:space:]]+)([[:space:]]*;)#\1127.0.0.1:$port\3#" "$src"
  } > "$tmp" || { rm -f "$tmp"; return 1; }
  if cmp -s "$tmp" "$dst"; then
    rm -f "$tmp"
  else
    chmod 0644 "$tmp" && mv -f "$tmp" "$dst"
  fi
}

# nginx includes per slot, regenerated whenever php.conf, php-wpsc.conf or
# php-rediscache.conf changes (cpcheck runs this on every centmin.sh start)
php_slot_nginx_sync() {
  local only=${1:-} f xy base rc=0
  # loops over every slot: keep the caller's slot_* paths
  local slot_xy slot_prefix slot_scandir slot_conf slot_ini slot_unit slot_unitfile slot_logrotate slot_logdir slot_pid slot_port slot_reg
  for f in "$PHP_SLOT_REG_DIR"/[0-9][0-9].conf; do
    [[ -f "$f" ]] || continue
    xy=$(awk -F= '$1 == "SLOT" {print $2}' "$f")
    [[ -z "$only" || "$only" = "$xy" ]] || continue
    php_slot_paths "$xy" || continue
    if [[ ! -f "$PHP_SLOT_NGINX/php.conf" ]]; then
      php_slot_fail "$PHP_SLOT_NGINX/php.conf is missing, so the slot nginx includes cannot be made"
      return 1
    fi
    # a failure for one slot or file leaves the others regenerated
    for base in php php-wpsc php-rediscache; do
      [[ "$base" = php || -f "$PHP_SLOT_NGINX/$base.conf" ]] || continue
      php_slot_clone "$PHP_SLOT_NGINX/$base.conf" "$PHP_SLOT_NGINX/php$xy${base#php}.conf" "$slot_port" || rc=1
    done
  done
  return "$rc"
}

# a WordPress site's update script: run WP-CLI and reload PHP-FPM on the site's PHP
php_slot_wp_updater() {
  local w=$1 new=$2
  [[ -f "$w" ]] || return 0
  sed -E -i -e 's#^(PATH=)(/usr/local/php[0-9]{2}/bin:)+#\1#' \
    -e "s#^([[:space:]]*systemctl reload )php([0-9]{2})?-fpm\$#\1php${new}-fpm#" "$w" || return 1
  [[ -z "$new" ]] || sed -i "s#^PATH=#PATH=/usr/local/php$new/bin:#" "$w"
}

# a switch step failed or was interrupted: put the vhost files back (switch's locals)
php_slot_switch_undo() {
  if tar xzf "$backup" -C / 2>/dev/null; then
    php_slot_fail "$1: the $domain vhost files were restored from $backup"
  else
    php_slot_fail "$1, and the $domain vhost files could not be restored: restore them with: tar xzf $backup -C /"
  fi
  return 1
}

# point a vhost's PHP at slot XY, or back at the primary PHP; an interrupt puts the files back
php_slot_vhost_switch() {
  local saved rc
  saved=$(trap -p $PHP_SLOT_SIGS)
  php_slot_vhost_switch_run "$@"
  rc=$?
  php_slot_trap_restore "$saved"
  return "$rc"
}

php_slot_vhost_switch_run() {
  local domain=${1:-} target=${2:-} reload=y new='' port files=() f backup fc orig orig_save='' orig_used=n line n br re
  local stock='    fastcgi_pass    wpfcgi_cache_php;' slotpass
  [[ "${3:-}" = --no-reload ]] && reload=n
  # 7.4 means slot 74, as for remove
  [[ "$target" =~ ^([78])\.([0-9])$ ]] && target=${BASH_REMATCH[1]}${BASH_REMATCH[2]}
  # an HTTPS-default vhost (nv -s yd, acmetool) keeps only domain.ssl.conf
  if [[ ! "$domain" =~ ^[A-Za-z0-9][A-Za-z0-9.-]*$ ]] ||
     [[ ! -f "$PHP_SLOT_NGINX/conf.d/$domain.conf" && ! -f "$PHP_SLOT_NGINX/conf.d/$domain.ssl.conf" ]]; then
    php_slot_fail "there is no nginx vhost $PHP_SLOT_NGINX/conf.d/$domain.conf or $domain.ssl.conf"
    return 1
  fi
  if [[ "$target" != primary ]]; then
    php_slot_paths "$target" && [[ -f "$slot_reg" ]] || { php_slot_fail "there is no PHP slot '$target'"; return 1; }
    systemctl is-active --quiet "$slot_unit" || { php_slot_fail "$slot_unit is not running"; return 1; }
    php_slot_nginx_sync "$target" || return 1
    new=$target
    port=90$target
  fi
  # a stopped nginx cannot reload: the change applies when it starts. A unit
  # still activating may have read the vhost before this edit, so it is reloaded
  if [[ "$reload" = y ]] && ! systemctl is-active --quiet nginx &&
     [[ "$(systemctl show -p ActiveState --value nginx 2>/dev/null)" != activating ]]; then
    reload=n
    php_slot_msg "nginx is not running: the $domain change applies when nginx starts"
  fi
  # only slot branches and slot ports are rewritten, never another phpNN include or port
  br=$(tr ' ' '|' <<< "$PHP_SLOT_BRANCHES")
  re=$(php_slot_port_re)
  slotpass="(127\.0\.0\.1|localhost):($re)[\"']?[[:space:]]*;"
  for f in "$PHP_SLOT_NGINX/conf.d/$domain.conf" "$PHP_SLOT_NGINX/conf.d/$domain.ssl.conf" \
    "$PHP_SLOT_NGINX/wpincludes/$domain"/*.conf "$PHP_SLOT_WPTOOLS/wp_updater_$domain.sh"; do
    [[ -f "$f" ]] && files+=("$f")
  done
  mkdir -p "${CENTMINLOGDIR}/phpslot" || return 1
  backup="${CENTMINLOGDIR}/phpslot/switch-$domain-$(date +%Y%m%d-%H%M%S)-$$$RANDOM.tar.gz"
  tar czf "$backup" "${files[@]}" 2>/dev/null || { php_slot_fail "could not back up the $domain vhost files"; return 1; }
  trap 'php_slot_switch_undo "the switch was interrupted"; exit 130' $PHP_SLOT_SIGS
  # one include swap covers php.conf, php-wpsc.conf and php-rediscache.conf, commented
  # alternatives included, so later cache mode toggles stay on the same PHP
  if ! sed -E -i "s#(include[[:space:]]+/usr/local/nginx/conf/php)(${br})?(-wpsc|-rediscache)?\.conf([[:space:]]*;)#\1${new}\3.conf\4#g" "${files[@]}"; then
    php_slot_switch_undo "could not edit the $domain vhost files"
    return 1
  fi
  n=$(grep -hE "^[^#]*include[[:space:]]+/usr/local/nginx/conf/php${new}(-wpsc|-rediscache)?\.conf[[:space:]]*;" "${files[@]}" | wc -l)
  # FastCGI cache sites pass PHP through their own include: keep its original line to restore
  fc="$PHP_SLOT_NGINX/wpincludes/$domain/php-fastcgicache.conf"
  orig="${CENTMINLOGDIR}/phpslot/$domain.fcgi-orig"
  if [[ -f "$fc" ]]; then
    # exactly one fastcgi_pass, on a line of its own (an inline second one counts too)
    if [[ "$(php_slot_pass_count "$fc")" -ne 1 || "$(grep -cE '^[[:space:]]*fastcgi_pass[[:space:]]' "$fc")" -ne 1 ]]; then
      php_slot_switch_undo "$fc needs exactly one active fastcgi_pass"
      return 1
    fi
    line=$(grep -m1 -E '^[[:space:]]*fastcgi_pass[[:space:]]' "$fc")
    if [[ -n "$new" ]]; then
      # save the line the site uses now, unless it is already a slot's: then keep the saved
      # one, or fall back to the stock upstream. The file is written once the switch works
      if ! grep -qE "$slotpass" <<< "$line"; then
        orig_save=$line
      elif [[ ! -f "$orig" ]]; then
        orig_save=$stock
      fi
      sed -E -i "s#^([[:space:]]*fastcgi_pass[[:space:]]+)[^;[:space:]]+([[:space:]]*;)#\1127.0.0.1:$port\2#" "$fc"
      if ! grep -qE "^[[:space:]]*fastcgi_pass[[:space:]]+127\.0\.0\.1:${port}[[:space:]]*;" "$fc"; then
        php_slot_switch_undo "could not point $fc at 127.0.0.1:$port"
        return 1
      fi
      n=$(( n + 1 ))
    elif [[ -f "$orig" ]] || grep -qE "$slotpass" <<< "$line"; then
      # the saved line goes only after nginx reloads; it must be one fastcgi_pass to a
      # backend that is not a slot, else the stock upstream is restored
      line=''
      if [[ -f "$orig" ]]; then
        line=$(cat "$orig")
        orig_used=y
      fi
      if [[ "$line" = *$'\n'* ]] || ! grep -qE '^[[:space:]]*fastcgi_pass[[:space:]]+[^;[:space:]]+[[:space:]]*;[[:space:]]*(#.*)?$' <<< "$line" ||
         grep -qE "$slotpass" <<< "$line"; then
        if [[ "$orig_used" = y ]]; then
          php_slot_msg "the saved fastcgi_pass line in $orig is not usable: restoring the stock wpfcgi_cache_php upstream in $fc"
        else
          php_slot_msg "no saved fastcgi_pass line for $domain: restoring the stock wpfcgi_cache_php upstream in $fc"
        fi
        line=$stock
      fi
      if ! { ORIG_LINE=$line awk '!done && /^[[:space:]]*fastcgi_pass[[:space:]]/ { print ENVIRON["ORIG_LINE"]; done = 1; next } { print }' "$fc" > "$fc.phpslot" &&
             cat "$fc.phpslot" > "$fc" && grep -qxF -- "$line" "$fc"; }; then
        rm -f "$fc.phpslot"
        php_slot_switch_undo "could not restore the fastcgi_pass line in $fc"
        return 1
      fi
      rm -f "$fc.phpslot"
      n=$(( n + 1 ))
    fi
  fi
  if (( n == 0 )); then
    php_slot_switch_undo "found no PHP include to switch in the $domain vhost files"
    return 1
  fi
  if ! php_slot_wp_updater "$PHP_SLOT_WPTOOLS/wp_updater_$domain.sh" "$new"; then
    php_slot_switch_undo "could not update $PHP_SLOT_WPTOOLS/wp_updater_$domain.sh"
    return 1
  fi
  if ! nginx -t >/dev/null 2>&1; then
    nginx -t
    php_slot_switch_undo "nginx -t failed"
    return 1
  fi
  # the files on disk must match what nginx runs: a failed reload puts them back
  if [[ "$reload" = y ]] && ! cmservice nginx reload >/dev/null; then
    php_slot_switch_undo "nginx did not reload (fix it with nginx -t, then ngxreload, and switch again)"
    return 1
  fi
  if [[ -n "$orig_save" ]] && ! { printf '%s\n' "$orig_save" > "$orig.tmp" && mv -f "$orig.tmp" "$orig"; }; then
    rm -f "$orig.tmp"
    php_slot_fail "could not save the $domain fastcgi_pass line to $orig: switching back restores the stock wpfcgi_cache_php upstream"
  fi
  [[ "$orig_used" = n ]] || rm -f "$orig"
  if [[ -n "$new" ]]; then
    php_slot_msg "$domain now uses PHP slot $new (127.0.0.1:$port); previous files: $backup"
  else
    php_slot_msg "$domain now uses the primary PHP; previous files: $backup"
  fi
  # the FastCGI cache key has no PHP version in it
  [[ ! -f "$fc" ]] || php_slot_msg "note: pages already in the $domain FastCGI cache keep the previous PHP's output until they expire or the cache is purged"
}

# menu 22: offer the running slots that WordPress 7 can use (PHP 7.4+) before the
# PHP preflight; does nothing, and reads no input, when no slot exists
wp_php_select() {
  local f xy ver choice list=''
  # loops over every slot: keep the caller's slot_* paths
  local slot_xy slot_prefix slot_scandir slot_conf slot_ini slot_unit slot_unitfile slot_logrotate slot_logdir slot_pid slot_port slot_reg
  local -A usable=()
  unset WP_PHP_BACKEND WP_PHP_CLI WP_PHP_CONF WP_PHP_PORT WP_PHP_FPM WP_PHPSLOT_ID
  for f in "$PHP_SLOT_REG_DIR"/[0-9][0-9].conf; do
    [[ -f "$f" ]] || continue
    xy=$(awk -F= '$1 == "SLOT" {print $2}' "$f")
    php_slot_paths "$xy" || continue
    (( 10#$xy >= 74 )) && systemctl is-active --quiet "$slot_unit" || continue
    ver=$(awk -F= '$1 == "VERSION" {print $2}' "$f")
    usable[$xy]=1
    list+=" $xy (PHP $ver)"
  done
  choice=${WP_PHPSLOT:-}
  # 7.4 means slot 74, as for phpslot switch and remove
  [[ "$choice" =~ ^([78])\.([0-9])$ ]] && choice=${BASH_REMATCH[1]}${BASH_REMATCH[2]}
  # menu 22 without prompts (WP_NONINTERACTIVE='y') takes the slot from WP_PHPSLOT only
  if [[ -z "$choice" && -n "$list" && -t 0 && "$WP_NONINTERACTIVE" != [yY] ]]; then
    echo "PHP-FPM slots:$list"
    read -ep "PHP for this WordPress site - enter a slot number, or press Enter for the primary PHP: " choice
  fi
  [[ -z "$choice" || "$choice" = primary ]] && return 0
  [[ -n "${usable[$choice]:-}" ]] || { php_slot_fail "'$choice' is not a running PHP slot of PHP 7.4 or newer"; return 1; }
  php_slot_paths "$choice"
  php_slot_nginx_sync "$choice" || return 1
  WP_PHPSLOT_ID=$choice
  WP_PHP_CLI=$slot_prefix/bin/php
  WP_PHP_CONF=php$choice.conf
  WP_PHP_PORT=$slot_port
  WP_PHP_FPM=$slot_prefix/sbin/php-fpm
  # the preflight's perl validator reads it from the environment
  export WP_PHP_BACKEND=127.0.0.1:$slot_port
  echo "This WordPress site will use PHP slot $choice on $WP_PHP_BACKEND"
}

# keep every slot port out of automatic source port use: a busy outgoing connection on
# 127.0.0.1:90XY would otherwise make the slot fail to start with EADDRINUSE
php_slot_ports_apply() {
  # zz- sorts after every numbered file, 99-sysctl.conf (/etc/sysctl.conf) included, so it
  # is applied last at boot; 99-centminmod-phpslots.conf is the name phpslot used before
  local conf=/etc/sysctl.d/zz-centminmod-phpslots.conf oldconf=/etc/sysctl.d/99-centminmod-phpslots.conf
  local tmp f p t a b old cur val n seen=' ' keep=() want=() own=()
  # OpenVZ has no such setting; LXC, Docker and nspawn may mount /proc/sys read-only
  [[ -r /proc/sys/net/ipv4/ip_local_reserved_ports && -w /proc/sys/net/ipv4/ip_local_reserved_ports ]] || return 0
  # $1: a slot port to reserve before its first start, ahead of its registry entry
  [[ "${1:-}" =~ ^90[0-9]{2}$ ]] && want+=("$1")
  for f in "$PHP_SLOT_REG_DIR"/[0-9][0-9].conf; do
    [[ -f "$f" ]] || continue
    p=$(awk -F= '$1 == "PORT" {print $2}' "$f")
    [[ "$p" =~ ^90[0-9]{2}$ && " ${want[*]} " != *" $p "* ]] && want+=("$p")
  done
  old=$(sed -n 's/^# phpslot ports:[[:space:]]*//p' "$conf" "$oldconf" 2>/dev/null | head -1)
  # without the current list, writing one would drop the admin's own reservations
  cur=$(tr ',' ' ' < /proc/sys/net/ipv4/ip_local_reserved_ports) || return 1
  # the kernel joins adjacent ports into ranges (9080-9200): split the part of a range
  # inside the slot port space 9006-9099, so a removed slot's port can be dropped on its own
  for t in $cur; do
    if [[ "$t" =~ ^([0-9]+)-([0-9]+)$ ]] && (( 10#${BASH_REMATCH[1]} <= 9099 && 10#${BASH_REMATCH[2]} >= 9006 )); then
      a=$(( 10#${BASH_REMATCH[1]} )) b=$(( 10#${BASH_REMATCH[2]} ))
      (( a < 9005 )) && val+=" $a-9005"
      (( a == 9005 )) && val+=" 9005"
      for (( n = (a > 9006 ? a : 9006); n <= (b < 9099 ? b : 9099); n++ )); do val+=" $n"; done
      (( b == 9100 )) && val+=" 9100"
      (( b > 9100 )) && val+=" 9100-$b"
    else
      val+=" $t"
    fi
  done
  # phpslot owns only the ports it reserved: those it recorded, plus slot ports nobody
  # had reserved yet. A port the admin reserved first stays when its slot goes
  for p in "${want[@]}"; do
    [[ " $old " = *" $p "* || " $val " != *" $p "* ]] && own+=("$p")
  done
  # cpcheck reserves 9000-9005 only when nothing is reserved yet, so always keep them
  for t in 9000-9005 $val "${want[@]}"; do
    [[ " $old " = *" $t "* && " ${want[*]} " != *" $t "* ]] && continue
    [[ "$seen" = *" $t "* ]] && continue
    seen+="$t "
    keep+=("$t")
  done
  val=$(IFS=,; echo "${keep[*]}")
  if (( ${#want[@]} )); then
    tmp=$(mktemp "$conf.XXXXXX") || return 1
    printf '%s\n' '# managed by centmin-cli.sh phpslot: PHP-FPM slot ports stay out of automatic source port use' \
      "# phpslot ports: ${own[*]}" "net.ipv4.ip_local_reserved_ports = $val" > "$tmp" || { rm -f "$tmp"; return 1; }
    chmod 0644 "$tmp" && mv -f "$tmp" "$conf" && rm -f "$oldconf" && sysctl -q -p "$conf" >/dev/null
  else
    rm -f "$conf" "$oldconf"
    sysctl -q -w "net.ipv4.ip_local_reserved_ports=$val" >/dev/null
  fi
}

# after a library update: name each slot that can no longer load a library it links
php_slot_libs_check() {
  local f xy ver missing
  # loops over every slot: keep the caller's slot_* paths
  local slot_xy slot_prefix slot_scandir slot_conf slot_ini slot_unit slot_unitfile slot_logrotate slot_logdir slot_pid slot_port slot_reg
  for f in "$PHP_SLOT_REG_DIR"/[0-9][0-9].conf; do
    [[ -f "$f" ]] || continue
    xy=$(awk -F= '$1 == "SLOT" {print $2}' "$f")
    php_slot_paths "$xy" || continue
    ver=$(awk -F= '$1 == "VERSION" {print $2}' "$f")
    missing=$(for b in "$slot_prefix/sbin/php-fpm" "$slot_prefix"/lib/php/extensions/*/*.so; do
      [[ -f "$b" ]] && ldd "$b" 2>/dev/null | awk '/not found/ {print $1}'
    done | sort -u | tr '\n' ' ')
    if [[ -n "$missing" ]]; then
      cecho "WARNING: PHP slot $xy cannot load ${missing% }; rebuild it with: centmin-cli.sh phpslot upgrade $ver" $boldyellow
    fi
  done
  return 0
}

# an upgrade or ext change that did not finish leaves its copies or its marker behind
php_slot_recovery_hint() {
  # a marker that matches the registry holds nothing to restore (the next build drops it)
  [[ -e "$slot_prefix.phpslot-prev" || -e "$slot_scandir.phpslot-prev" ]] ||
    { [[ -e "$PHP_SLOT_REG_DIR/.$slot_xy.tx" ]] && ! cmp -s "$PHP_SLOT_REG_DIR/.$slot_xy.tx" "$slot_reg"; } || return 0
  php_slot_fail "an earlier upgrade or ext change of slot $slot_xy did not finish: phpslot upgrade $(awk -F= '$1 == "VERSION" {print $2}' "$slot_reg" 2>/dev/null) prints how to restore its copy"
}

php_slot_remove() {
  local arg=${1:-} xy users archive f clones=() inputs=() state enabled ours=n
  if [[ "$arg" =~ ^[0-9]{2}$ ]]; then
    xy=$arg
  elif [[ "$arg" =~ ^([78])\.([0-9])(\.[0-9]+)?$ ]]; then
    xy=${BASH_REMATCH[1]}${BASH_REMATCH[2]}
  else
    php_slot_usage
    return 1
  fi
  php_slot_paths "$xy" || return 1
  # only phpslot-made state counts: a lone phpXY-fpm.service may be someone else's
  if [[ ! -f "$slot_reg" && ! -f "$slot_prefix/.centminmod-phpslot" ]] && ! php_slot_unit_ours; then
    php_slot_fail "there is no PHP slot $xy"
    return 1
  fi
  # phpslot never stops a unit it did not write, so it must not delete the files one runs
  if [[ -e "$slot_unitfile" ]] && ! php_slot_unit_ours && systemctl is-active --quiet "$slot_unit"; then
    php_slot_fail "$slot_unitfile was not made by phpslot and $slot_unit is running: stop it first"
    return 1
  fi
  php_slot_lock || return 1
  # a site still served by the slot would break: switch it back first (nginx loads *.conf)
  users=$(grep -rlE --include='*.conf' "^[^#]*(include[[:space:]]+/usr/local/nginx/conf/php${xy}(-wpsc|-rediscache)?\.conf[[:space:]]*;|127\.0\.0\.1:${slot_port}[^0-9])" \
    "$PHP_SLOT_NGINX/conf.d" "$PHP_SLOT_NGINX/wpincludes" 2>/dev/null)
  if [[ -n "$users" ]]; then
    php_slot_fail "slot $xy still serves these nginx files; switch the sites back to the primary PHP first:"
    printf '  %s\n' $users >&2
    return 1
  fi
  for f in "$PHP_SLOT_NGINX/php${xy}.conf" "$PHP_SLOT_NGINX/php${xy}-wpsc.conf" "$PHP_SLOT_NGINX/php${xy}-rediscache.conf"; do
    [[ -f "$f" ]] && head -1 "$f" | grep -q '^# generated by centmin-cli.sh phpslot' && clones+=("$f")
  done
  # every file nginx loads, wildcard includes and files outside conf.d and wpincludes too:
  # refuse while it loads a slot include or passes PHP to the slot port
  nginx -t >/dev/null 2>&1 || { php_slot_fail "nginx -t fails: fix the nginx configuration before removing slot $xy"; return 1; }
  if ! users=$(nginx -T 2>/dev/null); then
    php_slot_fail "could not read the nginx configuration with nginx -T: nothing was removed"
    return 1
  fi
  if ! users=$(awk -v inc="^$PHP_SLOT_NGINX/php${xy}(-wpsc|-rediscache)?[.]conf\$" -v port="$slot_port" '
      /^# configuration file .*:$/ { f = substr($0, 22); sub(/:$/, "", f); if (f ~ inc) print f " (a slot " substr(port, 3) " include nginx loads)"; next }
      { l = $0; sub(/(^|[[:space:]])#.*/, "", l) }
      l ~ ("(^|[[:space:];{])(fastcgi_pass|server)[[:space:]]+[\"'\'']?(127[.]0[.]0[.]1|localhost):" port "[\"'\'']?([[:space:];]|$)") && f !~ inc { print f }' <<< "$users"); then
    php_slot_fail "could not scan the nginx configuration: nothing was removed"
    return 1
  fi
  if [[ -n "$users" ]]; then
    php_slot_fail "nginx still loads a slot $xy include, or passes PHP to 127.0.0.1:$slot_port, in these files; point them at another PHP first:"
    sort -u <<< "$users" | sed 's/^/  /' >&2
    return 1
  fi
  mkdir -p "${CENTMINLOGDIR}/phpslot" || return 1
  archive="${CENTMINLOGDIR}/phpslot/php${xy}-removed-$(date +%Y%m%d-%H%M%S).tar.gz"
  # archive every one of these that exists, completely, before anything is deleted: an
  # unfinished upgrade's copies and marker hold the settings of the last good build
  for f in "$slot_scandir" "$slot_conf" "$slot_ini" "$slot_reg" "$slot_unitfile" "$slot_unitfile.d" \
           "$slot_scandir.phpslot-prev" "$slot_prefix.phpslot-prev/etc/php-fpm.conf" "$slot_prefix.phpslot-prev/lib/php.ini" \
           "$PHP_SLOT_REG_DIR/.$xy.tx"; do
    [[ -e "$f" ]] && inputs+=("$f")
  done
  if (( ${#inputs[@]} )); then
    if ! tar czf "$archive" "${inputs[@]}" 2>/dev/null || ! tar tzf "$archive" >/dev/null 2>&1; then
      php_slot_fail "could not archive slot $xy to $archive: nothing was removed"
      return 1
    fi
  else
    archive='(nothing to archive)'
  fi
  if php_slot_unit_ours; then
    systemctl is-enabled --quiet "$slot_unit" 2>/dev/null && enabled=y
    systemctl disable --now --quiet "$slot_unit" 2>/dev/null
    state=$(systemctl is-active "$slot_unit" 2>/dev/null)
    if [[ ! "$state" =~ ^(inactive|failed)$ ]]; then
      [[ "$enabled" != y ]] || systemctl enable --quiet "$slot_unit" 2>/dev/null
      php_slot_fail "could not stop $slot_unit (state: ${state:-unknown}): its files were archived to $archive, nothing was removed"
      return 1
    fi
    rm -f "$slot_unitfile"
    rm -rf "$slot_unitfile.d"
  fi
  [[ -f "$slot_logrotate" ]] && php_slot_logrotate_ours && rm -f "$slot_logrotate"
  systemctl daemon-reload
  [[ -f "$slot_prefix/.centminmod-phpslot" || -f "$slot_reg" ]] && ours=y
  # the registry goes before the includes, so a sync running meanwhile cannot make them again
  rm -f "$slot_reg"
  [[ "$ours" != y ]] || rm -rf "$slot_prefix" "$slot_prefix.phpslot-prev" "$slot_scandir.phpslot-prev" "$PHP_SLOT_REG_DIR/.$xy.tx" "$PHP_SLOT_REG_DIR/.$xy.tx.new"
  # the slot's PECL extension build trees (php_slot_extensions) and phpslot ext's stand-in ccache
  rm -rf "$slot_scandir" "$slot_logdir" "${DIR_TMP:-/svr-setup}/phpslot$xy-ext" "${DIR_TMP:-/svr-setup}/phpslot$xy-nocache"
  (( ${#clones[@]} == 0 )) || rm -f "${clones[@]}"
  php_slot_ports_apply
  php_libs_lock_warn
  php_slot_msg "slot $xy removed; its php.ini, scan dir and php-fpm.conf (and an unfinished upgrade's copies) are in $archive"
}

# read-only checks, before any slot file is written or the child build starts
php_slot_admit() {
  local mode=$1 ver=$2 xy min primary listen frag f t p
  [[ "$(uname -m)" = x86_64 ]] || { php_slot_fail "PHP slots are supported on x86_64 only"; return 1; }
  min=$(php_slot_min_branch) || { php_slot_fail "PHP slots are supported on EL8, EL9 and EL10 only"; return 1; }
  systemctl show-environment >/dev/null 2>&1 || { php_slot_fail "PHP slots need systemd running as the service manager"; return 1; }
  xy=$(php_slot_branch "$ver") || { php_slot_fail "'$ver' is not a stable PHP release number (X.Y.Z)"; return 1; }
  [[ " $PHP_SLOT_BRANCHES " = *" $xy "* ]] || { php_slot_fail "PHP ${ver%.*} is not a supported slot branch ($PHP_SLOT_BRANCHES)"; return 1; }
  if (( 10#$xy < 10#$min )); then
    php_slot_fail "PHP ${ver%.*} does not build on this OS: the lowest slot branch here is ${min:0:1}.${min:1:1}"
    return 1
  fi
  # custom_config.inc settings that would place slot files elsewhere: refuse before any write
  # (phpslot ext configures no PHP, so PHP_EXTRAOPTS does not matter to it)
  php_slot_check_scanbase || return 1
  [[ "$mode" = ext ]] || php_slot_extraopts_check || return 1
  php_slot_paths "$xy" || return 1
  # before php_slot_prepare writes: a link in the slot would put those writes (the sentinel,
  # php.ini, php-fpm.conf, the build, the extension inis) into another PHP's files. Every link
  # under the prefix must resolve inside it (bin/phar -> phar.phar does)
  [[ ! -L "$slot_scandir" ]] || { php_slot_fail "$slot_scandir is a symlink: PHP slots need their own directories"; return 1; }
  if [[ -e "$slot_prefix" || -L "$slot_prefix" ]]; then
    [[ ! -L "$slot_prefix" ]] || { php_slot_fail "$slot_prefix is a symlink: PHP slots need their own directories"; return 1; }
    # compared physically: /usr/local itself may be a link
    p=$(cd "$slot_prefix" && pwd -P) || { php_slot_fail "could not resolve $slot_prefix"; return 1; }
    # the scan must finish: a find that fails part way would read as "no links"
    t=$(find "$slot_prefix" -type l -exec sh -c 'for f; do r=$(readlink -f -- "$f") || exit 1; case "$r" in "$0"/*) ;; *) printf "%s\n" "$f" ;; esac; done' "$p" {} +) ||
      { php_slot_fail "could not check the links under $slot_prefix"; return 1; }
    [[ -z "$t" ]] || { php_slot_fail "${t%%$'\n'*} links outside $slot_prefix: PHP slots need their own files"; return 1; }
  fi
  # the build and the extension installers write inis in the scan dir: no links there at all
  if [[ -d "$slot_scandir" ]]; then
    t=$(find "$slot_scandir" -type l) || { php_slot_fail "could not check the links in $slot_scandir"; return 1; }
    [[ -z "$t" ]] || { php_slot_fail "${t%%$'\n'*} is a symlink: copy the file into $slot_scandir instead"; return 1; }
  fi
  # a hard link shares its file with another PHP: a copy over it changes both
  t=$(find "$slot_scandir" "$slot_ini" "$slot_conf" -maxdepth 1 -type f -links +1 2>/dev/null)
  [[ -z "$t" ]] || { php_slot_fail "${t%%$'\n'*} is hard-linked to another file: give the slot its own copy"; return 1; }
  # add and upgrade both rewrite the unit and logrotate files: only phpslot's own
  if { [[ -e "$slot_unitfile" ]] && ! php_slot_unit_ours; } || ! php_slot_logrotate_ours; then
    php_slot_fail "$slot_unitfile or $slot_logrotate already exists and was not made by phpslot"
    return 1
  fi
  # a unit of that name elsewhere (/usr/lib/systemd/system, /run) is another program's
  frag=$(systemctl show -p FragmentPath --value "$slot_unit" 2>/dev/null)
  if [[ -n "$frag" && "$frag" != "$slot_unitfile" ]]; then
    php_slot_fail "$frag already defines $slot_unit: PHP slot $xy cannot use that service name"
    return 1
  fi
  if [[ "$mode" = add ]]; then
    # an existing slot of the primary's branch can still be upgraded
    primary=$("${CMM_PHP_CONFIG:-/usr/local/bin/php-config}" --version 2>/dev/null | cut -d . -f1,2 | tr -d .)
    [[ "$primary" =~ ^[5-9][0-9]$ ]] || { php_slot_fail "could not read the primary PHP version with php-config"; return 1; }
    [[ "$primary" != "$xy" ]] || { php_slot_fail "PHP ${ver%.*} is the primary PHP version: upgrade it with centmin.sh menu 5"; return 1; }
    [[ ! -f "$slot_reg" ]] || { php_slot_fail "slot $xy already exists: use phpslot upgrade $ver"; return 1; }
    # a failed add leaves its prefix (with the marker) and maybe its unit behind, so a retry may reuse them
    if [[ -e "$slot_prefix" && ! -f "$slot_prefix/.centminmod-phpslot" ]]; then
      php_slot_fail "$slot_prefix already exists and was not made by phpslot"
      return 1
    fi
    # the scan dir too: an add takes no copy of it, and the extension step rewrites its inis
    if [[ -e "$slot_scandir" && ! -f "$slot_prefix/.centminmod-phpslot" ]]; then
      php_slot_fail "$slot_scandir already exists and was not made by phpslot: move it aside first"
      return 1
    fi
    listen=$(ss -ltnH "sport = :$slot_port" 2>/dev/null) || { php_slot_fail "could not check port $slot_port with ss"; return 1; }
    if [[ -n "$listen" ]]; then
      php_slot_fail "port $slot_port is already in use"
      return 1
    fi
  else
    [[ -f "$slot_reg" ]] || { php_slot_fail "slot $xy does not exist: use phpslot add $ver"; return 1; }
  fi
  PHP_SLOT_ADMITTED=$xy
}

# $1: seconds to wait for another phpslot command to finish (default: do not wait).
# centmin.sh and centmin-cli.sh unset PHP_SLOT_LOCK_FD at start, so a set one is this shell's
php_slot_lock() {
  [[ -z "${PHP_SLOT_LOCK_FD:-}" ]] || return 0
  exec {PHP_SLOT_LOCK_FD}>>"$PHP_SLOT_LOCK" || { unset PHP_SLOT_LOCK_FD; return 1; }
  if ! if [[ -n "${1:-}" ]]; then flock -w "$1" "$PHP_SLOT_LOCK_FD"; else flock -n "$PHP_SLOT_LOCK_FD"; fi; then
    php_slot_unlock
    php_slot_fail "another phpslot command is running"
    return 1
  fi
}

# menu 22 runs inside the centmin.sh menu loop: release the lock once its switch is done.
# flock -u first: a process started meanwhile may hold a copy of the descriptor
php_slot_unlock() {
  [[ -n "${PHP_SLOT_LOCK_FD:-}" ]] || return 0
  flock -u "$PHP_SLOT_LOCK_FD" 2>/dev/null
  exec {PHP_SLOT_LOCK_FD}>&-
  unset PHP_SLOT_LOCK_FD
}

php_slot_render_conf() {
  local tpl="$SCRIPT_DIR/config/php-fpm/php-fpm.conf" tmp
  # the same template rule as a menu 5 php-fpm.conf overwrite
  [[ "${TOTALMEM:-0}" -ge 2097152 ]] || tpl="$SCRIPT_DIR/config/php-fpm/php-fpm-min.conf"
  tmp=$(mktemp "$slot_conf.XXXXXX") || return 1
  sed -e "s|^pid = .*|pid = $slot_pid|" \
      -e "s|/var/log/php-fpm/|$slot_logdir/|g" \
      -e '/^;*include=.*phpfpmd/d' \
      -e "s|^\[www\]\$|[www$slot_xy]|" \
      -e "s|^listen = 127\.0\.0\.1:9000\$|listen = 127.0.0.1:$slot_port|" \
      -e "s|^;listen = /var/run/php-fpm/php-fpm\.sock\$|;listen = /run/php$slot_xy-fpm/php-fpm.sock|" \
      -e "s|^pm\.status_path = /phpstatus\$|pm.status_path = /phpstatus$slot_xy|" \
      -e "s|^ping\.path = /phpping\$|ping.path = /phpping$slot_xy|" \
      "$tpl" > "$tmp" || { rm -f "$tmp"; return 1; }
  # no primary path, port or pool name may survive the render
  if grep -Eq '/var/log/php-fpm/|/var/run/php-fpm/|127\.0\.0\.1:9000$|^\[www\]$' "$tmp" ||
     ! grep -qx "listen = 127.0.0.1:$slot_port" "$tmp" || ! grep -qx "pid = $slot_pid" "$tmp"; then
    rm -f "$tmp"
    php_slot_fail "could not render $slot_conf from $tpl"
    return 1
  fi
  chmod 0644 "$tmp" && mv -f "$tmp" "$slot_conf"
}

# slot files the child build expects; an existing slot keeps its php-fpm.conf
php_slot_prepare() {
  local f
  mkdir -p "$slot_prefix/etc" "$slot_prefix/lib" "$slot_scandir" "$slot_logdir" || return 1
  [[ -f "$slot_prefix/.centminmod-phpslot" ]] || echo "Centmin Mod PHP slot $slot_xy" > "$slot_prefix/.centminmod-phpslot" || return 1
  # menu 5 backs up php.ini before replacing it, so a new slot starts with an empty one
  [[ -f "$slot_ini" ]] || : > "$slot_ini" || return 1
  if [[ ! -f "$slot_scandir/curlcainfo.ini" && -f /etc/centminmod/php.d/curlcainfo.ini ]]; then
    cp -p /etc/centminmod/php.d/curlcainfo.ini "$slot_scandir/curlcainfo.ini" || return 1
  fi
  if [[ ! -f "$slot_conf" ]]; then
    php_slot_render_conf || return 1
    # PHP_TUNING=y sizes only the primary pool, so it must not turn the slot sizing off
    CMM_PHPFPM_CONF="$slot_conf" PHP_TUNING=n phpfpm_children_auto
  fi
  # PHP-FPM workers run as nginx and write the pool logs
  for f in www-error www-slow www-php.error; do
    [[ -f "$slot_logdir/$f.log" ]] || { touch "$slot_logdir/$f.log" && chmod 0666 "$slot_logdir/$f.log"; } || return 1
  done
}

php_slot_is_container() {
  # the same container rule as tools/php-systemd.sh for the primary php-fpm.service
  [[ -f /.dockerenv || -f /proc/user_beancounters ]] || systemd-detect-virt --container --quiet 2>/dev/null
}

php_slot_render_unit() {
  local ver=$1 tmp extra=('Nice=-10')
  if php_slot_is_container; then
    extra=('LimitSTACK=2097152')
  fi
  tmp=$(mktemp "$slot_unitfile.XXXXXX") || return 1
  {
    printf '%s\n' '[Unit]' \
      "Description=PHP ${ver%.*} FastCGI Process Manager (Centmin Mod PHP slot $slot_xy)" \
      'After=syslog.target network.target' 'StartLimitIntervalSec=30' 'StartLimitBurst=5' '' \
      '[Service]' 'Type=forking' "RuntimeDirectory=$slot_unit" 'RuntimeDirectoryMode=0755' \
      "PIDFile=$slot_pid" \
      "ExecStart=$slot_prefix/sbin/php-fpm --daemonize --fpm-config $slot_conf --pid $slot_pid" \
      'ExecReload=/bin/kill -USR2 $MAINPID' 'KillSignal=SIGQUIT' 'KillMode=mixed' \
      'PrivateTmp=true' 'LimitNOFILE=262144' 'LimitNPROC=16384' "${extra[@]}" \
      'Restart=on-failure' 'RestartSec=5s' '' '[Install]' 'WantedBy=multi-user.target'
  } > "$tmp" || { rm -f "$tmp"; return 1; }
  chmod 0644 "$tmp" && mv -f "$tmp" "$slot_unitfile"
}

php_slot_render_logrotate() {
  local tmp
  tmp=$(mktemp "$slot_logrotate.XXXXXX") || return 1
  printf '%s\n' "$slot_logdir/*.log {" '        daily' '        dateext' '        missingok' \
    '        rotate 10' '        compress' '        delaycompress' '        notifempty' \
    '        sharedscripts' '        create 0666 root root' '        postrotate' \
    "        /bin/kill -SIGUSR1 \$(cat $slot_pid 2>/dev/null) 2>/dev/null || true" \
    '        endscript' '}' > "$tmp" || { rm -f "$tmp"; return 1; }
  chmod 0644 "$tmp" && mv -f "$tmp" "$slot_logrotate"
}

# the phpslot PECL extensions the slot's scan dir enables; "parked" adds those whose ini a build
# set aside as <name>.ini.missing-so (its .so was gone), which the next build restores. PHP 8.3
# and older build imap in, so an imap.ini on such a slot is not phpslot's
php_slot_ext_enabled() {
  local e list=''
  for e in $PHP_SLOT_EXTS; do
    [[ "$e" = imap && "${slot_xy:-0}" -lt 84 ]] && continue
    [[ -f "$slot_scandir/$e.ini" || ( "${1:-}" = parked && -f "$slot_scandir/$e.ini.missing-so" ) ]] && list+="${list:+ }$e"
  done
  printf '%s\n' "$list"
}

# DIR NAME: the ini file of a phpslot extension in a scan dir, <name>.ini or a parked
# <name>.ini.missing-so; status 1 when there is neither
php_slot_ext_inifile() {
  local f
  for f in "$1/$2.ini" "$1/$2.ini.missing-so"; do
    [[ ! -e "$f" ]] || { printf '%s\n' "$f"; return 0; }
  done
  return 1
}

# the registry's EXTENSIONS list, one space between names; status 1 for a slot registered
# before phpslot built them, 2 when the registry cannot be read or the list names something
# phpslot does not build (never mistaken for an old slot)
php_slot_ext_recorded() {
  local rc line e list='' toks=()
  line=$(grep '^EXTENSIONS=' "$slot_reg" 2>/dev/null); rc=$?
  [[ "$rc" -eq 0 ]] || return "$(( rc == 1 ? 1 : 2 ))"
  # phpslot writes one EXTENSIONS line: a hand-edited second one does not add a second list
  line=${line##*$'\n'}
  read -ra toks <<< "${line#EXTENSIONS=}"
  for e in "${toks[@]}"; do
    [[ " $PHP_SLOT_EXTS " = *" $e "* ]] || { php_slot_fail "$slot_reg: '$e' in its EXTENSIONS list is not a PECL extension phpslot builds ($PHP_SLOT_EXTS)"; return 2; }
    # PHP 8.3 and older build imap in: a hand-edited imap there is not phpslot's to build or remove
    [[ "$e" = imap && "${slot_xy:-0}" -lt 84 ]] && continue
    [[ " $list " = *" $e "* ]] || list+="${list:+ }$e"
  done
  printf '%s\n' "$list"
}

# phpslot ext add|remove NAME: the recorded list (or what the scan dir enables or has parked,
# on a slot registered before) with NAME added or taken out, in build order
php_slot_ext_change() {
  local op=$1 name=$2 cur e list='' rc
  cur=$(php_slot_ext_recorded); rc=$?
  case "$rc" in
    0) ;;
    1) cur=$(php_slot_ext_enabled parked) ;;
    *) php_slot_fail "could not read the EXTENSIONS list in $slot_reg"; return 1 ;;
  esac
  if [[ "$op" = add ]]; then
    [[ " $cur " != *" $name "* ]] || { php_slot_fail "slot $slot_xy already has $name"; return 1; }
    cur+=" $name"
  else
    [[ " $cur " = *" $name "* ]] || { php_slot_fail "slot $slot_xy does not have $name"; return 1; }
  fi
  for e in $PHP_SLOT_EXTS; do
    [[ " $cur " = *" $e "* && ! ( "$op" = remove && "$e" = "$name" ) ]] && list+="${list:+ }$e"
  done
  printf '%s\n' "$list"
}

php_slot_write_registry() {
  local ver=$1 tmp added now exts
  now=$(date -u +%Y-%m-%dT%H:%M:%SZ)
  # EXTENSIONS: the slot's list the child built and checked (PHP_SLOT_TX_RECORD), else, for
  # a best-effort build, what it left enabled. The next upgrade rebuilds that list
  if [[ -n "${PHP_SLOT_TX_RECORD+set}" ]]; then
    exts=$PHP_SLOT_TX_RECORD
  else
    exts=$(php_slot_ext_enabled)
  fi
  mkdir -p "$PHP_SLOT_REG_DIR" || return 1
  added=$(awk -F= '$1 == "ADDED" {print $2}' "$slot_reg" 2>/dev/null)
  tmp=$(mktemp "$PHP_SLOT_REG_DIR/.$slot_xy.XXXXXX") || return 1
  printf 'SLOT=%s\nVERSION=%s\nPORT=%s\nADDED=%s\nUPDATED=%s\nEXTENSIONS=%s\n' \
    "$slot_xy" "$ver" "$slot_port" "${added:-$now}" "$now" "$exts" > "$tmp" || { rm -f "$tmp"; return 1; }
  chmod 0644 "$tmp" && mv -f "$tmp" "$slot_reg"
}

# the running service must be this slot's binary at this version, listening on its port
php_slot_healthy() {
  local ver=$1 pid exe n
  for (( n = 0; n < 20; n++ )); do
    [[ -n "$(ss -ltnH "src 127.0.0.1:$slot_port" 2>/dev/null)" ]] && break
    sleep 0.5
  done
  systemctl is-active --quiet "$slot_unit" || { php_slot_fail "$slot_unit is not active"; return 1; }
  pid=$(systemctl show -p MainPID --value "$slot_unit")
  [[ "$pid" =~ ^[1-9][0-9]*$ ]] || { php_slot_fail "$slot_unit has no main process"; return 1; }
  # the listener nginx uses (127.0.0.1:90XY) must be this unit's master, not another program
  ss -ltnpH "src 127.0.0.1:$slot_port" 2>/dev/null | grep -qF "pid=$pid," || { php_slot_fail "127.0.0.1:$slot_port is not served by $slot_unit (main PID $pid)"; return 1; }
  # both resolved: /usr/local may be a link (a replaced binary shows as "... (deleted)")
  exe=$(readlink -f "/proc/$pid/exe" 2>/dev/null)
  [[ -n "$exe" && "$exe" = "$(readlink -f "$slot_prefix/sbin/php-fpm" 2>/dev/null)" ]] || { php_slot_fail "$slot_unit runs '$exe', not $slot_prefix/sbin/php-fpm"; return 1; }
  # the binary the master runs (not deleted, so the file on disk) must be the expected version
  [[ "$("$slot_prefix/sbin/php-fpm" -n -v 2>/dev/null | awk 'NR == 1 {print $2}')" = "$ver" ]] || { php_slot_fail "$slot_prefix/sbin/php-fpm is not PHP $ver"; return 1; }
}

# an add that failed or was interrupted: take its service out again, so add can be retried
php_slot_add_cleanup() {
  if php_slot_unit_ours; then
    systemctl disable --now --quiet "$slot_unit" 2>/dev/null
    [[ "$(systemctl is-active "$slot_unit" 2>/dev/null)" =~ ^(inactive|failed)$ ]] ||
      php_slot_fail "could not stop $slot_unit; stop it with: systemctl stop $slot_unit"
    rm -f "$slot_unitfile"
  fi
  [[ -f "$slot_logrotate" ]] && php_slot_logrotate_ours && rm -f "$slot_logrotate"
  systemctl daemon-reload
  # releases the port reserved before the first start
  php_slot_ports_apply
}

# write the registry and mark the build committed as one step that no signal can split
php_slot_commit() {
  local saved rc
  saved=$(trap -p $PHP_SLOT_SIGS)
  trap '' $PHP_SLOT_SIGS
  php_slot_write_registry "$1" && PHP_SLOT_COMMITTED=y
  rc=$?
  # recorded: the copies taken before the build are no longer the good one
  if [[ "$rc" -eq 0 ]] && ! rm -f "$PHP_SLOT_REG_DIR/.$slot_xy.tx" "$PHP_SLOT_REG_DIR/.$slot_xy.tx.new"; then
    php_slot_fail "slot $slot_xy is recorded on the new build, but $PHP_SLOT_REG_DIR/.$slot_xy.tx could not be removed: remove it by hand (it is the old registry)"
  fi
  php_slot_trap_restore "$saved"
  return "$rc"
}

# parent side, after the child build: install the service, start it and check it
php_slot_activate() {
  local mode=$1 ver=$2
  # reserve the port before the first start: an outgoing connection could take it otherwise
  php_slot_ports_apply "$slot_port" || php_slot_fail "could not reserve port $slot_port (net.ipv4.ip_local_reserved_ports)"
  # the slot counts as added or upgraded only once it is enabled and registered: every
  # earlier failure on add removes the service again, so add can be retried
  if php_slot_render_unit "$ver" && php_slot_render_logrotate && systemctl daemon-reload &&
     { PHP_SLOT_RESTARTED=y; systemctl restart "$slot_unit"; } && php_slot_healthy "$ver" &&
     systemctl enable --quiet "$slot_unit" && php_slot_commit "$ver"; then
    # recorded: an interrupt from here on keeps the new build
    php_slot_nginx_sync "$slot_xy" || php_slot_fail "could not write the nginx includes for slot $slot_xy; run: centmin-cli.sh phpslot sync"
    # version lock the libraries every PHP links, this slot included
    php_libs_lock_warn
    return 0
  fi
  journalctl -u "$slot_unit" --no-pager -n 20 2>/dev/null
  if [[ "$mode" = add ]]; then
    php_slot_add_cleanup
    php_slot_fail "slot $slot_xy did not start; its service was removed. Files stay in $slot_prefix for inspection"
  else
    php_slot_fail "slot $slot_xy did not start on PHP $ver; see the journal above"
  fi
  return 1
}

# put back the PHP_SLOT_SIGS handling as `trap -p` printed it (centmin-cli.sh sets its own)
php_slot_trap_restore() {
  trap - $PHP_SLOT_SIGS
  eval "$1"
}

# upgrade: put the slot back as it was before the build. With $2 = y the new build was
# started, so the service restarts onto the restored files; else it restarts only if down
php_slot_rollback() {
  local prev=$1 restart=${2:-n} saved rc=0
  [[ -d "$slot_prefix.phpslot-prev" && -d "$slot_scandir.phpslot-prev" ]] || return 1
  # a second Ctrl-C must not stop the restore half way
  saved=$(trap -p $PHP_SLOT_SIGS)
  trap '' $PHP_SLOT_SIGS
  if ! { rm -rf "$slot_prefix" "$slot_scandir" && mv "$slot_prefix.phpslot-prev" "$slot_prefix" && mv "$slot_scandir.phpslot-prev" "$slot_scandir"; }; then
    php_slot_fail "could not restore slot $slot_xy from $slot_prefix.phpslot-prev"
    rc=1
  elif ! { rm -f "$PHP_SLOT_REG_DIR/.$slot_xy.tx"; php_slot_render_unit "$prev" && systemctl daemon-reload; }; then
    php_slot_fail "slot $slot_xy files are back on PHP $prev, but its service file is not: run centmin-cli.sh phpslot upgrade $prev"
    rc=1
  elif [[ "$restart" != y ]] && systemctl is-active --quiet "$slot_unit"; then
    php_slot_msg "slot $slot_xy is back on its previous PHP $prev build"
  elif systemctl restart "$slot_unit" && php_slot_healthy "$prev"; then
    php_slot_msg "slot $slot_xy is back on its previous PHP $prev build"
  else
    php_slot_fail "slot $slot_xy was restored to PHP $prev but did not start: journalctl -u $slot_unit"
    rc=1
  fi
  php_slot_trap_restore "$saved"
  return "$rc"
}

# An EL8 PHP 7.0-7.3 build installs the system libicu-devel with --allowerasing, which
# erases the Remi libicuNN-devel the primary PHP builds with: put missing ones back
php_slot_icu_restore() {
  local pkg
  for pkg in "$@"; do
    rpm -q "$pkg" >/dev/null 2>&1 && continue
    php_slot_msg "reinstalling $pkg, which the PHP slot build replaced"
    yum -y -q install "$pkg" --allowerasing --enablerepo=remi --disablerepo=epel --disablerepo=mariadb ||
      php_slot_fail "could not reinstall $pkg; run: yum -y install $pkg --allowerasing --enablerepo=remi --disablerepo=epel --disablerepo=mariadb"
  done
  return 0
}

# Ctrl-C, Ctrl-Z, Ctrl-\, a hangup or a TERM during php_slot_build: undo what is not recorded
# yet, then stop with the signal's exit status. The PHP_SLOT_TX_* globals hold the build's state
php_slot_build_interrupted() {
  trap '' $PHP_SLOT_SIGS
  # the signal can land inside a helper with its own local slot_* (another slot's): reset them
  php_slot_paths "$PHP_SLOT_TX_XY" || exit "${1:-130}"
  php_slot_icu_restore "${PHP_SLOT_TX_ICU[@]}"
  if [[ "$PHP_SLOT_COMMITTED" = y ]]; then
    rm -rf "$slot_prefix.phpslot-prev" "$slot_scandir.phpslot-prev"
  elif [[ -n "$PHP_SLOT_TX_PREV" && "$PHP_SLOT_TX_COPIED" != y ]]; then
    # stopped while the copies were made: the slot itself is untouched
    rm -rf "$slot_prefix.phpslot-prev" "$slot_scandir.phpslot-prev"
    rm -f "$PHP_SLOT_REG_DIR/.$slot_xy.tx" "$PHP_SLOT_REG_DIR/.$slot_xy.tx.new"
  elif [[ -n "$PHP_SLOT_TX_PREV" ]]; then
    php_slot_rollback "$PHP_SLOT_TX_PREV" "$PHP_SLOT_RESTARTED"
  elif [[ "$PHP_SLOT_TX_MODE" = add ]]; then
    php_slot_add_cleanup
  fi
  exit "${1:-130}"
}

# mode add or upgrade: build PHP $2 (and its PECL extensions) into the slot.
# mode ext: $2 is the slot's running version; $3 add rebuilds only its PECL extensions with
# $4 added, $3 remove takes $4 out without a rebuild, under the same copies, rollback and
# signal handling as upgrade
php_slot_build() {
  local mode=$1 ver=${2:-} op=${3:-} name=${4:-} rc reg_ver cur saved icu_list f copies=() exts extonly=n marker
  [[ -n "$ver" ]] || { php_slot_usage; return 1; }
  php_slot_admit "$mode" "$ver" || return 1
  php_slot_lock || return 1
  # the first check ran before the lock: check again now that this command holds it
  php_slot_admit "$mode" "$ver" || return 1
  PHP_SLOT_COMMITTED=n PHP_SLOT_RESTARTED=n PHP_SLOT_TX_XY=$slot_xy PHP_SLOT_TX_MODE=$mode PHP_SLOT_TX_PREV='' PHP_SLOT_TX_COPIED=n
  PHP_SLOT_TX_ICU=()
  unset PHP_SLOT_TX_RECORD
  marker=$PHP_SLOT_REG_DIR/.$slot_xy.tx
  if [[ "$mode" = add ]]; then
    # copies or a marker with no registry are left by a remove that was cut short: not this slot's
    rm -rf "$slot_prefix.phpslot-prev" "$slot_scandir.phpslot-prev" "$marker" "$marker.new"
  else
    reg_ver=$(awk -F= '$1 == "VERSION" {print $2}' "$slot_reg")
    cur=$("$slot_prefix/bin/php" -n -r 'echo PHP_VERSION;' 2>/dev/null)
    for f in "$slot_prefix" "$slot_scandir"; do
      [[ -e "$f.phpslot-prev" ]] && copies+=("$f")
    done
    if (( ${#copies[@]} )); then
      # the marker (a copy of the registry as it was) is written once the copies are complete
      # and removed when the build is recorded or restored: with it, the copies and the marker
      # are the good build. Without it the copies are disposable when the live slot runs its
      # recorded version: a recorded build whose cleanup was cut short, a copy cut short
      # before its marker was written, or copies an older phpslot left
      if [[ ! -e "$marker" && -n "$reg_ver" && "$cur" = "$reg_ver" && -x "$slot_prefix/sbin/php-fpm" && -d "$slot_scandir" ]]; then
        rm -rf "$slot_prefix.phpslot-prev" "$slot_scandir.phpslot-prev" "$marker.new"
        [[ ! -e "$slot_prefix.phpslot-prev" && ! -e "$slot_scandir.phpslot-prev" ]] || { php_slot_fail "could not remove the leftover copies $slot_prefix.phpslot-prev and $slot_scandir.phpslot-prev"; return 1; }
      else
        # the marker is renamed into place complete: one without a SLOT line is not the old registry
        grep -q '^SLOT=' "$marker" 2>/dev/null; rc=$?
        if [[ "$rc" -eq 2 && -e "$marker" ]]; then
          php_slot_fail "an earlier upgrade or ext change of slot $slot_xy stopped before its copy was put back, and its marker $marker (the registry as it was) cannot be read: check both before you restore anything"
          return 1
        fi
        php_slot_fail "an earlier upgrade or ext change of slot $slot_xy stopped before its copy was put back. Check the copy, then restore it with this one command (each step runs only if the one before it worked, and a copy already put back is skipped, so it is safe to run again):"
        for f in "${copies[@]}"; do printf '  { [ ! -e %s.phpslot-prev ] || { rm -rf %s && mv %s.phpslot-prev %s; }; } && \\\n' "$f" "$f" "$f" "$f" >&2; done
        if [[ "$rc" -eq 0 ]]; then
          printf '  { [ ! -e %s ] || mv -f %s %s; } && \\\n' "$marker" "$marker" "$slot_reg" >&2
        elif [[ -e "$marker" ]]; then
          printf '  rm -f %s && \\\n' "$marker" >&2
        fi
        printf '  systemctl restart %s\n' "$slot_unit" >&2
        return 1
      fi
    elif [[ -e "$marker" ]]; then
      # a marker with no copies is left by a restore or a remove cut short. One that matches the
      # registry (or is incomplete) holds nothing the registry does not; else a restore of the
      # copies stopped before the registry was put back
      grep -q '^SLOT=' "$marker" 2>/dev/null; rc=$?
      cmp -s "$marker" "$slot_reg"; f=$?
      if [[ "$rc" -eq 2 || "$f" -gt 1 ]]; then
        php_slot_fail "could not compare $marker with $slot_reg: check both, then remove the marker or move it over the registry"
        return 1
      elif [[ "$f" -eq 0 || "$rc" -eq 1 ]]; then
        rm -f "$marker" "$marker.new"
      else
        # a restore cut short before the registry went back, or a commit whose marker unlink failed
        php_slot_fail "$marker (the registry from before an upgrade or ext change) is still there, with no copies. If you put the copies back by hand, finish the restore with:"
        printf '  mv -f %s %s && systemctl restart %s\n' "$marker" "$slot_reg" "$slot_unit" >&2
        php_slot_fail "if the slot runs the build $slot_reg records (check: centmin-cli.sh phpslot ext $slot_xy), remove the marker instead:"
        printf '  rm -f %s\n' "$marker" >&2
        return 1
      fi
    fi
    if [[ "$mode" = ext ]]; then
      # the version phpslot ext read before the lock may be stale: use the live one
      [[ "$(php_slot_branch "$cur")" = "$slot_xy" ]] || { php_slot_fail "$slot_prefix/bin/php reports '$cur', not a PHP ${slot_xy:0:1}.${slot_xy:1:1} release"; return 1; }
      ver=$cur
    fi
    # roll back to the build that is copied aside: the version it runs, else the recorded one
    PHP_SLOT_TX_PREV=${cur:-$reg_ver}
    [[ -n "$PHP_SLOT_TX_PREV" ]] || { php_slot_fail "slot $slot_xy has no recorded version and $slot_prefix/bin/php does not run: remove the slot and add it again"; return 1; }
  fi
  # the PECL extensions the child builds: the menu 5 toggles for a new slot, the toggles plus
  # what its scan dir already enables for one registered before phpslot built them, else the
  # recorded list. ext remove only takes the one extension out (no rebuild of the others)
  case "$mode" in
    add) exts=@toggles ;;
    upgrade)
      exts=$(php_slot_ext_recorded); rc=$?
      case "$rc" in
        0) ;;
        1) exts=$(php_slot_ext_enabled parked); exts="@toggles${exts:+ $exts}" ;;
        *) php_slot_fail "could not read the EXTENSIONS list in $slot_reg"; return 1 ;;
      esac ;;
    ext)
      exts=$(php_slot_ext_change "$op" "$name") || return 1
      extonly=y
      [[ "$op" != remove ]] || extonly="remove $name" ;;
  esac
  # the slot's own list must build and load in full: the registry records it as checked
  [[ "$exts" = @toggles* ]] || PHP_SLOT_TX_RECORD=$exts
  # the ICU headers packages a PHP build may erase (EL8 PHP 7.2/7.3), restored after it;
  # phpslot ext builds no PHP
  if [[ "$mode" != ext ]]; then
    icu_list=$(rpm -qa --qf '%{NAME}\n' 'libicu*-devel' 2>/dev/null) || { php_slot_fail "could not list the installed libicu*-devel packages with rpm"; return 1; }
    [[ -z "$icu_list" ]] || mapfile -t PHP_SLOT_TX_ICU <<< "$icu_list"
  fi
  php_slot_prepare || return 1
  # an interrupted build still gets the primary's ICU headers back and the slot restored; set
  # before the copies, so an interrupt while they are made drops them (the slot is untouched)
  saved=$(trap -p $PHP_SLOT_SIGS)
  trap 'php_slot_build_interrupted 130' INT
  trap 'php_slot_build_interrupted 143' TERM
  trap 'php_slot_build_interrupted 129' HUP
  trap 'php_slot_build_interrupted 148' TSTP
  trap 'php_slot_build_interrupted 131' QUIT
  if [[ "$mode" != add ]]; then
    # the child installs over the slot: keep the current build to restore on failure, and mark
    # the copies as the good build until this one is recorded (see the check above).
    # The marker is written complete and renamed into place, so a partial one is never the marker
    if ! { cp -a "$slot_prefix" "$slot_prefix.phpslot-prev" && cp -a "$slot_scandir" "$slot_scandir.phpslot-prev" &&
           rm -f "$marker.new" && cp -p "$slot_reg" "$marker.new" && mv -f "$marker.new" "$marker"; }; then
      rm -rf "$slot_prefix.phpslot-prev" "$slot_scandir.phpslot-prev"
      rm -f "$marker" "$marker.new"
      php_slot_fail "could not copy slot $slot_xy aside before the $mode"
      php_slot_trap_restore "$saved"
      return 1
    fi
    PHP_SLOT_TX_COPIED=y
  fi
  if [[ "$mode" = ext && "$op" = remove ]]; then
    php_slot_msg "removing $name from slot $slot_xy (PHP $ver); it keeps: ${exts:-none}"
  elif [[ "$mode" = ext ]]; then
    php_slot_msg "rebuilding the PECL extensions of slot $slot_xy (PHP $ver): ${exts:-none}"
  else
    php_slot_msg "building PHP $ver as slot $slot_xy in $slot_prefix"
  fi
  # the child checks that it runs under this command's lock through the inherited descriptor
  CMM_PHP_SLOT=$slot_xy CMM_PHP_SLOT_PREPARED=$slot_xy CMM_PHP_SLOT_LOCK_FD=$PHP_SLOT_LOCK_FD \
  CMM_PHP_SLOT_EXTS=$exts CMM_PHP_SLOT_EXTONLY=$extonly \
    "$SCRIPT_DIR/centmin-cli.sh" phpupgrade "$ver"
  rc=$?
  php_slot_icu_restore "${PHP_SLOT_TX_ICU[@]}"
  if [[ "$rc" -ne 0 || ! -x "$slot_prefix/sbin/php-fpm" ]]; then
    [[ "$rc" -ne 0 ]] || rc=1
    php_slot_fail "the PHP $ver slot $mode failed (status $rc); see the PHP upgrade log in $CENTMINLOGDIR"
    [[ -z "$PHP_SLOT_TX_PREV" ]] || php_slot_rollback "$PHP_SLOT_TX_PREV" n
    php_slot_trap_restore "$saved"
    return "$rc"
  fi
  if ! php_slot_activate "$mode" "$ver"; then
    [[ -z "$PHP_SLOT_TX_PREV" ]] || php_slot_rollback "$PHP_SLOT_TX_PREV" "$PHP_SLOT_RESTARTED"
    php_slot_trap_restore "$saved"
    return 1
  fi
  php_slot_trap_restore "$saved"
  rm -rf "$slot_prefix.phpslot-prev" "$slot_scandir.phpslot-prev"
  rm -f "$marker" "$marker.new"
  php_slot_msg "PHP $ver slot $slot_xy is running as $slot_unit on 127.0.0.1:$slot_port"
  [[ "$mode" = ext ]] || php_slot_msg "php.ini: $slot_ini, extra settings: $slot_scandir/zz-*.ini, logs: $slot_logdir"
  ! exts=$(php_slot_ext_recorded) || php_slot_msg "PECL extensions: ${exts:-none}"
}

# phpslot ext XY: list the slot's PECL extensions and whether they load.
# phpslot ext XY add NAME: rebuild the slot's extensions with NAME added.
# phpslot ext XY remove NAME: take NAME out of the slot, without a rebuild
php_slot_ext() {
  local arg=${1:-} op=${2:-} name=${3:-} nargs=$# xy ver e rec rc why vid
  if [[ "$arg" =~ ^[0-9]{2}$ ]]; then
    xy=$arg
  elif [[ "$arg" =~ ^([78])\.([0-9])(\.[0-9]+)?$ ]]; then
    xy=${BASH_REMATCH[1]}${BASH_REMATCH[2]}
  else
    php_slot_usage
    return 1
  fi
  php_slot_paths "$xy" || return 1
  [[ -f "$slot_reg" ]] || { php_slot_fail "there is no PHP slot $xy"; return 1; }
  ver=$("$slot_prefix/bin/php" -n -r 'echo PHP_VERSION;' 2>/dev/null)
  if [[ -z "$ver" ]]; then
    php_slot_fail "$slot_prefix/bin/php does not run: rebuild the slot with phpslot upgrade"
    php_slot_recovery_hint
    return 1
  fi
  # admission derives the slot from this version: it must be this slot's branch
  if [[ "$(php_slot_branch "$ver")" != "$xy" ]]; then
    php_slot_fail "$slot_prefix/bin/php reports '$ver', not a PHP ${xy:0:1}.${xy:1:1} release"
    php_slot_recovery_hint
    return 1
  fi
  # which extensions build on this PHP: a number, or nothing is decided here
  vid=$("$slot_prefix/bin/php" -n -r 'echo PHP_VERSION_ID;' 2>/dev/null)
  [[ "$vid" =~ ^[0-9]+$ ]] || { php_slot_fail "$slot_prefix/bin/php did not report its PHP_VERSION_ID: run this again"; return 1; }
  if [[ "$nargs" -eq 1 ]]; then
    # an ext change or upgrade running now takes the inis out while it rebuilds them
    php_slot_lock || return 1
    rec=$(php_slot_ext_recorded); case $? in
      0) ;;
      1) rec=$(php_slot_ext_enabled parked)
         echo "slot $xy was registered before phpslot built PECL extensions: the next phpslot upgrade builds the ones menu 5 turns on plus those listed here, unless a phpslot ext change records this list first" ;;
      *) php_slot_fail "could not read the EXTENSIONS list in $slot_reg"; return 1 ;;
    esac
    echo "slot $xy (PHP $ver) PECL extensions: ${rec:-none}"
    rc=0
    for e in $rec; do
      # the slot's own ini set, whatever the caller's shell points PHP at
      env -u PHPRC -u PHP_INI_SCAN_DIR "$slot_prefix/bin/php" -r 'exit(extension_loaded($argv[1]) ? 0 : 3);' -- "$(php_slot_ext_module "$e")" >/dev/null 2>&1
      case $? in
        0) printf '  %-11s loaded\n' "$e" ;;
        3) if [[ ! -e "$slot_scandir/$e.ini" && -e "$slot_scandir/$e.ini.missing-so" ]]; then
             printf '  %-11s NOT LOADED (parked as %s.ini.missing-so: the next phpslot upgrade rebuilds it)\n' "$e" "$e"
           else
             printf '  %-11s NOT LOADED\n' "$e"
           fi ;;
        *) printf '  %-11s UNKNOWN (the slot php failed to run)\n' "$e"; rc=1 ;;
      esac
    done
    rec=''
    for e in $PHP_SLOT_EXTS; do php_slot_ext_unsupported "$e" "$vid" "${ver%.*}" >/dev/null || rec+="${rec:+ }$e"; done
    echo "phpslot can build for PHP ${ver%.*}: $rec"
    return "$rc"
  fi
  [[ "$op" = add || "$op" = remove ]] || { php_slot_usage; return 1; }
  # one name, matched whole: 'redis memcache' must not pass as two adjacent names
  for e in $PHP_SLOT_EXTS; do [[ "$name" = "$e" ]] && break; done
  [[ "$name" = "$e" ]] || { php_slot_fail "'$name' is not a PECL extension phpslot can build: $PHP_SLOT_EXTS"; return 1; }
  # refused here, before any copy, with or without its ini: no release of it builds on this PHP
  # (memcache, mcrypt and swoole on PHP 8.6, swoole before 8.1, ionCube on 8.0 and 8.5+),
  # or it is not a PECL build there (imap before 8.4), or not on its build (imap on a ZTS PHP)
  if [[ "$op" = add ]] && why=$(php_slot_ext_unsupported "$name" "$vid" "${ver%.*}"); then
    php_slot_fail "$why"
    return 1
  fi
  # a slot registered before phpslot built extensions records its scan dir's list on this
  # change: an ini there of an extension with no release for this PHP (built by hand) would be
  # recorded and fail every later build, so it is taken out first. Removing one such extension
  # is always allowed (any other one recorded with the rest is then taken out the same way)
  php_slot_ext_recorded >/dev/null 2>&1
  if [[ $? -eq 1 ]] && ! { [[ "$op" = remove ]] && php_slot_ext_unsupported "$name" "$vid" "${ver%.*}" >/dev/null; }; then
    for e in $(php_slot_ext_enabled parked); do
      [[ "$e" != "$name" ]] || continue
      why=$(php_slot_ext_unsupported "$e" "$vid" "${ver%.*}") || continue
      php_slot_fail "$why, but $(php_slot_ext_inifile "$slot_scandir" "$e") is there: take it out first with: centmin-cli.sh phpslot ext $xy remove $e"
      return 1
    done
  fi
  if [[ "$op" = add && ! -e "$slot_scandir/$name.ini" ]]; then
    # a module of that name the slot already loads (built by hand, from another ini) is not
    # phpslot's to replace: a second copy would load twice
    env -u PHPRC -u PHP_INI_SCAN_DIR "$slot_prefix/bin/php" -r 'exit(extension_loaded($argv[1]) ? 0 : 3);' -- "$(php_slot_ext_module "$name")" >/dev/null 2>&1
    case $? in
      0) php_slot_fail "slot $xy already loads $name from another ini file: remove that line and its .so first, or keep it as it is"; return 1 ;;
      3) ;;
      *) php_slot_fail "could not check whether slot $xy already loads $name ($slot_prefix/bin/php failed to run)"; return 1 ;;
    esac
  fi
  php_slot_build ext "$ver" "$op" "$name"
}

php_slot_list() {
  local f xy ver state found=n
  # loops over every slot: keep the caller's slot_* paths
  local slot_xy slot_prefix slot_scandir slot_conf slot_ini slot_unit slot_unitfile slot_logrotate slot_logdir slot_pid slot_port slot_reg
  printf '%-5s %-10s %-6s %-10s %s\n' SLOT VERSION PORT STATE PREFIX
  for f in "$PHP_SLOT_REG_DIR"/[0-9][0-9].conf; do
    [[ -f "$f" ]] || continue
    xy=$(awk -F= '$1 == "SLOT" {print $2}' "$f")
    php_slot_paths "$xy" || { echo "invalid registry file: $f"; continue; }
    found=y
    ver=$("$slot_prefix/bin/php" -n -r 'echo PHP_VERSION;' 2>/dev/null) || ver=missing
    state=$(systemctl is-active "$slot_unit" 2>/dev/null)
    printf '%-5s %-10s %-6s %-10s %s\n' "$xy" "$ver" "$slot_port" "${state:-unknown}" "$slot_prefix"
  done
  # phpslot files left without a registry entry, for example by a failed add; another
  # program's /usr/local/phpXY or phpXY-fpm.service is not listed
  local seen=' '
  for f in /usr/local/php[0-9][0-9] /etc/systemd/system/php[0-9][0-9]-fpm.service; do
    [[ -e "$f" && "$f" =~ php([0-9]{2}) ]] || continue
    xy=${BASH_REMATCH[1]}
    # one row per slot, also when both its prefix and its unit are left
    [[ "$seen" != *" $xy "* && ! -f "$PHP_SLOT_REG_DIR/$xy.conf" ]] && php_slot_paths "$xy" || continue
    if [[ "$f" = "$slot_prefix" ]]; then
      [[ -f "$slot_prefix/.centminmod-phpslot" ]] || continue
    else
      php_slot_unit_ours || continue
    fi
    found=y
    seen+="$xy "
    printf '%-5s %-10s %-6s %-10s %s\n' "$xy" - - orphan "$f"
  done
  [[ "$found" = y ]] || echo "no PHP slots"
}

php_slot_main() {
  local cmd=${1:-}
  shift
  # an argument a command does not take (remove 74 --dry-run) stops it before anything runs
  case "$cmd:$#" in
    add:1|upgrade:1|list:0|remove:1|switch:2|sync:0|ext:1|ext:3) ;;
    add:2|upgrade:2)
      [[ "$2" = --force ]] || { php_slot_usage; return 1; }
      # older builds needed --force on EL8; it is no longer used
      set -- "$1"
      ;;
    *) php_slot_usage; return 1 ;;
  esac
  case "$cmd" in
    add|upgrade) php_slot_build "$cmd" "$@" ;;
    list) php_slot_list ;;
    remove) php_slot_remove "$@" ;;
    switch) php_slot_lock && php_slot_vhost_switch "$@" ;;
    sync) php_slot_lock && php_slot_nginx_sync && php_slot_msg "slot nginx includes are up to date" ;;
    ext) php_slot_ext "$@" ;;
    *) php_slot_usage; return 1 ;;
  esac
}

# ----------------------------------------------------------------------------
# child side: called from the menu 5 build code when CMM_PHP_SLOT is set

php_slot_check_scanbase() {
  # every slot path is fixed under /etc/centminmod and /usr/local/phpXY; an explicit
  # CONFIGSCANBASE='/etc/centminmod' in custom_config.inc is the default and allowed
  local base=${CONFIGSCANBASE:-/etc/centminmod}
  if [[ "${base%/}" != /etc/centminmod ]] ||
     grep -Es '^[[:space:]]*(export[[:space:]]+)?CONFIGSCANBASE=' /etc/centminmod/custom_config.inc |
       grep -qvE "CONFIGSCANBASE=['\"]?/etc/centminmod/?['\"]?[[:space:]]*(#.*)?$"; then
    php_slot_fail "custom_config.inc changes CONFIGSCANBASE: PHP slots need the default /etc/centminmod"
    return 1
  fi
}

# PHP_EXTRAOPTS (custom_config.inc) must not move any slot install path
php_slot_extraopts_check() {
  local bad
  bad=$(grep -oE -- '(--(prefix|exec-prefix|bindir|sbindir|libdir|libexecdir|includedir|datadir|datarootdir|mandir|sysconfdir|localstatedir|program-[a-z-]+|with-config-file-[a-z-]+|with-pear|with-layout)([=[:space:]]|$)|EXTENSION_DIR=)' <<< "${PHP_EXTRAOPTS:-}" | head -1)
  if [[ -n "$bad" ]]; then
    php_slot_fail "PHP_EXTRAOPTS sets ${bad%%[=[:space:]]*}, which would install files outside the slot"
    return 1
  fi
  # the pre-install check refuses this too, but only after a full compile
  if grep -qE -- '(^|[[:space:]])--(disable-opcache|enable-opcache=no)([[:space:]]|$)' <<< "${PHP_EXTRAOPTS:-}"; then
    php_slot_fail "PHP_EXTRAOPTS turns OPcache off: PHP slots are built with OPcache"
    return 1
  fi
}

# funct_phpupgrade: point the build at the slot before anything reads a path
php_slot_env_apply() {
  local ver=$1 xy
  if [[ "$ENABLE_MENU" = [yY] || "$INITIALINSTALL" = [yY] ]]; then
    php_slot_fail "slot builds run only through centmin-cli.sh phpslot"
    return 1
  fi
  xy=$(php_slot_branch "$ver") && [[ "$xy" = "$CMM_PHP_SLOT" ]] || { php_slot_fail "PHP '$ver' is not slot $CMM_PHP_SLOT"; return 1; }
  [[ "${CMM_PHP_SLOT_PREPARED:-}" = "$xy" ]] || { php_slot_fail "slot $xy was not prepared: use centmin-cli.sh phpslot"; return 1; }
  # the phpslot parent passes the descriptor of the lock it holds for the whole build: it must
  # be open on the lock file and lockable here (it is the parent's lock, so nobody else holds it)
  local fd=${CMM_PHP_SLOT_LOCK_FD:-}
  if [[ ! "$fd" =~ ^[0-9]+$ || "$(readlink "/proc/self/fd/$fd" 2>/dev/null)" != "$PHP_SLOT_LOCK" ]] || ! flock -n "$fd" 2>/dev/null; then
    php_slot_fail "slot $xy builds run only through centmin-cli.sh phpslot"
    return 1
  fi
  php_slot_check_scanbase || return 1
  php_slot_paths "$xy" || return 1
  [[ -f "$slot_conf" && -f "$slot_ini" && -d "$slot_scandir" ]] || { php_slot_fail "slot $xy files are missing"; return 1; }
  # before any ini maintenance: a linked prefix or scan dir would point it at another PHP's files
  [[ ! -L "$slot_prefix" && ! -L "$slot_scandir" ]] || { php_slot_fail "$slot_prefix or $slot_scandir is a symlink: PHP slots need their own directories"; return 1; }
  CMM_PHP_PREFIX=$slot_prefix
  CMM_PHP_CONFIG=$slot_prefix/bin/php-config
  CMM_PHP_INI=$slot_ini
  CMM_PHPFPM_CONF=$slot_conf
  CMM_PHPFPM_UNIT=$slot_unit
  export CONFIGSCANDIR=$slot_scandir
  # a caller's shell must not steer configure to other libraries or load another ini set
  # (MAKEFLAGS and friends could set EXTENSION_DIR= for every make install, PECL ones included)
  unset OPENSSL_CFLAGS OPENSSL_LIBS CURL_CFLAGS CURL_LIBS PKG_CONFIG_PATH LD_LIBRARY_PATH \
    PHPRC PHP_INI_SCAN_DIR PHPENCHANTOPT EXTENSION_DIR UALL INSTALL_ROOT \
    MAKEFLAGS MFLAGS GNUMAKEFLAGS MAKEOVERRIDES MAKEFILES
  # bare php, php-config and phpize resolve to the slot once it is installed
  export PATH="$slot_prefix/bin:$slot_prefix/sbin:$PATH"
  set +h
  if [[ "${CMM_PHP_SLOT_EXTONLY:-n}" = y ]]; then
    echo "PHP slot $xy: rebuilding the PECL extensions of PHP $ver in $slot_prefix, ini scan dir $slot_scandir"
  elif [[ "${CMM_PHP_SLOT_EXTONLY:-n}" != n ]]; then
    echo "PHP slot $xy: removing the ${CMM_PHP_SLOT_EXTONLY#remove } PECL extension from PHP $ver in $slot_prefix"
  else
    echo "PHP slot $xy: building PHP $ver into $slot_prefix, ini scan dir $slot_scandir"
  fi
}

# funct_phpconfigure, after its last custom_config.inc re-source
php_slot_force_toggles() {
  export CONFIGSCANDIR=/etc/centminmod/php$CMM_PHP_SLOT.d
  # the slot is stripped at activation, and only if the build would strip the primary
  CMM_PHP_SLOT_STRIP=${CMM_PHP_SLOT_STRIP:-$STRIPPHP}
  # primary-only steps: replay/legacy PGO and BOLT, staged installs, site maintenance
  # mode, php.ini tuning, standalone fileinfo and the PECL Zend OPcache
  PHP_PGO=n PHP_PGO_ALWAYS=n PHP_PGO_TRAINER=legacy PHP_BOLT=n
  PHP_UPDATEMAINTENANCE=n FPM_PHPFPM_INSTALLDIR_ENABLE=n PHP_TUNING=n STRIPPHP=n
  PHPFINFO_STANDALONE=n ZOPCACHE_OVERRIDE=n
  [[ "$OPCACHEOPT" != ' --disable-opcache' ]] || OPCACHEOPT=''
  php_slot_extraopts_check || return 1
  [[ -z "${EXTENSION_DIR:-}" ]] || { php_slot_fail "EXTENSION_DIR is set in the environment"; return 1; }
  # custom_config.inc was sourced again: an exported INSTALL_ROOT, MAKEFLAGS or MAKEFILES would
  # stage make install elsewhere, and PHPRC/PHP_INI_SCAN_DIR would point the extension load check
  # at other inis
  unset INSTALL_ROOT MAKEFLAGS MFLAGS GNUMAKEFLAGS MAKEOVERRIDES MAKEFILES PHPRC PHP_INI_SCAN_DIR
  # and a PATH it set must not put the primary's php, php-config or phpize first
  export PATH="$CMM_PHP_PREFIX/bin:$CMM_PHP_PREFIX/sbin:$PATH"
}

# php_upgrade_main, before make install (cwd fpm-build): the build must target the slot only
php_slot_preinstall_check() {
  local build="${DIR_TMP}/php-${phpver}/fpm-build" xy=$CMM_PHP_SLOT got want d
  want="/usr/local/php$xy|/etc/centminmod/php$xy.d|/usr/local/php$xy/lib|$phpver"
  got=$(cd "$build" && ./sapi/cli/php -n -r 'echo PHP_PREFIX,"|",PHP_CONFIG_FILE_SCAN_DIR,"|",PHP_CONFIG_FILE_PATH,"|",PHP_VERSION;') || return 1
  [[ "$got" = "$want" ]] || { php_slot_fail "built PHP reports $got, expected $want"; return 1; }
  # Makefile values are unexpanded (bindir = ${exec_prefix}/bin): let make resolve them
  got=$(cd "$build" && make -s --no-print-directory --eval \
    'cmm-slot-dirs: ; @printf "%s\n" "$(prefix)" "$(exec_prefix)" "$(bindir)" "$(sbindir)" "$(sysconfdir)" "$(includedir)" "$(libdir)" "$(mandir)" "$(datadir)" "$(localstatedir)" "$(EXTENSION_DIR)" "[$(program_prefix)][$(program_suffix)]"' \
    cmm-slot-dirs) || return 1
  [[ "$(tail -n 1 <<< "$got")" = '[][]' ]] || { php_slot_fail "the build renames its binaries (program prefix or suffix)"; return 1; }
  while IFS= read -r d; do
    [[ "$d" = '[][]' || "$d" = "/usr/local/php$xy" || "$d" = "/usr/local/php$xy/"* ]] && continue
    php_slot_fail "the build would install into '$d', outside /usr/local/php$xy"
    return 1
  done <<< "$got"
  # the exact configure argument, so --disable-opcache-jit still builds
  if grep -qE -- "'--(disable-opcache|enable-opcache=no)'" "$build/config.nice" 2>/dev/null; then
    php_slot_fail "the slot build has OPcache disabled"
    return 1
  fi
  # PHP 7.4/8.0 on EL9/EL10 must find the private OpenSSL through its own rpath
  if [[ "$PHP_CUSTOMSSL" = [yY] ]] && ! readelf -d "$build/sapi/fpm/php-fpm" | grep -E 'R(UN)?PATH' | grep -qF "${OPENSSL_CUSTOMPATH}/lib"; then
    php_slot_fail "php-fpm has no runpath to ${OPENSSL_CUSTOMPATH}/lib"
    return 1
  fi
  echo "PHP slot $xy: pre-install check passed"
}

# php_upgrade_main, in place of the primary php-fpm service restart
php_slot_fpm_activate() {
  local b
  "$CMM_PHP_PREFIX/sbin/php-fpm" -t -y "$CMM_PHPFPM_CONF" || return $?
  if [[ "${CMM_PHP_SLOT_STRIP:-n}" = [yY] && "$PHPDEBUGMODE" != [yY] ]]; then
    for b in "$CMM_PHP_PREFIX/bin/php" "$CMM_PHP_PREFIX/bin/php-cgi" "$CMM_PHP_PREFIX/sbin/php-fpm"; do
      [[ -f "$b" ]] || continue
      strip_php_binary "$b" || return $?
    done
  fi
  php_upgrade_stage=installed
  echo "PHP slot $CMM_PHP_SLOT: installed in $CMM_PHP_PREFIX; phpslot starts $CMM_PHPFPM_UNIT next"
}

# the menu 5 toggles (custom_config.inc) that turn each phpslot PECL extension on, for
# the slot PHP of VERNUM: PHPIMAP=y builds imap into PHP 8.3 and older, so it is a PECL
# build only from PHP 8.4
php_slot_ext_toggled() {
  local vernum=$1 e on list=''
  for e in $PHP_SLOT_EXTS; do
    case "$e" in
      igbinary) on=$IGBINARY_INSTALL ;;
      redis) on=$PHPREDIS ;;
      memcache) on=$PHP_MEMCACHE ;;
      memcached) on=$PHP_MEMCACHED ;;
      imagick) on=$PHPIMAGICK ;;
      mailparse) on=$PHPMAILPARSE ;;
      imap) on=$PHPIMAP
            (( vernum >= 80400 )) || on=n ;;
      timezonedb) on=$PHPTIMEZONEDB ;;
      mongodb) on=$PHPMONGODB ;;
      swoole) on=$PHPSWOOLE ;;
      zopfli) on=$PHPZOPFLI ;;
      brotli) on=$PHP_BROTLI ;;
      lz4) on=$PHP_LZFOUR ;;
      lzf) on=$PHP_LZF ;;
      zstd) on=$PHP_ZSTD ;;
      mcrypt) on=$PHP_MCRYPTPECL ;;
      ioncube) on=$PHPIONCUBE ;;
    esac
    [[ "$on" = [yY] ]] && list+="${list:+ }$e"
  done
  printf '%s\n' "$list"
}

# the module name PHP reports for a phpslot extension (extension_loaded, php -m)
php_slot_ext_module() {
  case "$1" in
    ioncube) printf '%s\n' 'ionCube Loader' ;;
    *) printf '%s\n' "$1" ;;
  esac
}

# NAME VERNUM X.Y: an extension with no release that builds on this PHP (the menu 5
# installers skip it the same way) prints why; status 1 when it builds. imap also reads the
# slot's php (CMM_PHP_PREFIX in the child build, else slot_prefix in the parent)
php_slot_ext_unsupported() {
  local e=$1 vernum=$2 mver=$3 pfx
  # a slot php that did not run gives no number: nothing is refused here, the build checks again
  [[ "$vernum" =~ ^[0-9]+$ ]] || return 1
  case "$e" in
    imap)
      (( vernum < 80400 )) && { echo "imap is not a PECL build for PHP $mver: PHP 8.3 and older build it in when PHPIMAP='y'"; return 0; }
      # the PHP manual advises against imap on a thread-safe (ZTS) PHP
      pfx=${CMM_PHP_PREFIX:-${slot_prefix:-}}
      [[ -n "$pfx" && "$("$pfx/bin/php" -n -r 'echo PHP_ZTS;' 2>/dev/null)" = 1 ]] &&
        { echo "imap is not built for a thread-safe (ZTS) PHP $mver: imap is not thread-safe"; return 0; } ;;
    memcache)
      (( vernum >= ${PHPMEMCACHE_MAXVERNUM:-80600} )) && { echo "memcache is not built for PHP $mver (no upstream support yet); memcached is"; return 0; } ;;
    swoole)
      (( vernum >= ${PHPSWOOLE_MAXVERNUM:-80600} )) && { echo "swoole is not built for PHP $mver (no upstream support yet)"; return 0; }
      # 5.0.0-6.1.11 and 6.2.0-6.2.4 let a request delete files; the fixed releases need PHP 8.1+
      (( vernum < 80100 )) && { echo "swoole is not built for PHP $mver: the releases with the upload file deletion fix (6.1.12+, 6.2.5+) need PHP 8.1 or newer"; return 0; } ;;
    mcrypt)
      (( vernum >= ${PHPMCRYPT_MAXVERNUM:-80600} )) && { echo "mcrypt is not built for PHP $mver (no upstream support yet)"; return 0; } ;;
    ioncube)
      (( vernum >= 80600 )) && { echo "ionCube has no loader for PHP $mver yet"; return 0; }
      # ionCube ships an 8.5 loader, but addons/ioncube.sh does not install it for 8.5 yet
      (( vernum >= 80500 )) && { echo "ionCube is not installed for PHP $mver yet: addons/ioncube.sh skips PHP $mver for the primary PHP too"; return 0; }
      (( vernum >= 80000 && vernum < 80100 )) && { echo "ionCube has no loader for PHP 8.0"; return 0; } ;;
  esac
  return 1
}

# mcrypt and the ionCube loader: the menu 5 addon scripts, which run as programs of their own
# and take the slot's php-config, prefix, scan dir and build dir from these
php_slot_addon() {
  local script=$1; shift
  [[ -x "$script" ]] || { echo "PHP slot $CMM_PHP_SLOT: $script is missing"; return 1; }
  CMM_PHP_CONFIG=$CMM_PHP_CONFIG CMM_PHP_PREFIX=$CMM_PHP_PREFIX CONFIGSCANDIR=$CONFIGSCANDIR DIR_TMP=$DIR_TMP \
    "$script" "$@"
}

php_slot_mcrypt() {
  local mver=$1 v=80
  [[ "$mver" != 7.[234] ]] || v=${mver/./}
  [[ -x "$CM_INSTALLDIR/addons/php$v-mcrypt.sh" ]] || { echo "PHP slot $CMM_PHP_SLOT: $CM_INSTALLDIR/addons/php$v-mcrypt.sh is missing"; return 1; }
  # libmcrypt is installed when missing, as menu 5 does; with libmcrypt installed, a slot adds
  # only its -devel headers at that version (php_mcrypt_libs)
  php_mcrypt_libs || return 1
  php_slot_addon "$CM_INSTALLDIR/addons/php$v-mcrypt.sh" menu
}

# a phpslot extension a best-effort build left out (skipped, failed or not loadable): take
# out what it left and say how to try it again
php_slot_ext_drop() {
  local e=$1 ext_dir=$2
  rm -f "$CONFIGSCANDIR/$e.ini" "$ext_dir/$e.so" || { php_slot_fail "PHP slot $CMM_PHP_SLOT: could not remove $e"; return 1; }
  cecho "phpslot: PHP slot $CMM_PHP_SLOT is built without $e (see above); once the cause is fixed, add it with: centmin-cli.sh phpslot ext $CMM_PHP_SLOT add $e" $boldyellow
}

# the slot's extension dir, checked before anything is deleted from it or the scan dir: it must
# resolve inside the slot prefix and the scan dir must be the slot's own (a hand-edited
# php-config, a .. or a link would otherwise point the deletions at the primary PHP)
php_slot_ext_dir() {
  local d p a
  d=$(php_extension_dir) || { php_slot_fail "could not read the extension dir of slot $CMM_PHP_SLOT"; return 1; }
  if [[ "$d" = "$CMM_PHP_PREFIX"/* && "$d" != *..* && "$CONFIGSCANDIR" = "$slot_scandir" && ! -L "$CONFIGSCANDIR" ]] &&
     p=$(cd "$CMM_PHP_PREFIX" && pwd -P); then
    # the deepest part that exists must already be the slot's, before mkdir makes the rest
    a=$d
    while [[ ! -e "$a" && ! -L "$a" && "$a" = "$CMM_PHP_PREFIX"/* ]]; do a=${a%/*}; done
    if a=$(cd "$a" && pwd -P) && [[ "$a" = "$p" || "$a" = "$p"/* ]] &&
       mkdir -p "$d" && d=$(cd "$d" && pwd -P) && [[ "$d" = "$p"/* ]]; then
      printf '%s\n' "$d"
      return 0
    fi
  fi
  php_slot_fail "PHP slot $CMM_PHP_SLOT: extension dir $d or scan dir $CONFIGSCANDIR is not the slot's own"
  return 1
}

# php_upgrade_main (after make install) and php_slot_ext_only: build the slot's PECL
# extensions with the menu 5 installers, which use the slot's php, phpize and php-config
# when CMM_PHP_SLOT is set. An installer that skips an extension (a missing system library,
# a PHP version it does not support) writes no ini.
# CMM_PHP_SLOT_EXTS from the phpslot parent is the slot's list (recorded, or changed by
# phpslot ext): each must build and load (a skip counts as a failure), else the build fails
# and the parent restores the slot. @toggles (a new slot), optionally followed by the names a
# slot registered before phpslot built extensions already enables, is best effort: one that
# is skipped or fails is left out with a hint, and the PHP build goes on
php_slot_extensions() {
  local req=${CMM_PHP_SLOT_EXTS-@toggles} want='' e ext_dir ver mver vernum out rc built='' skipped='' failed='' strict=y what why toks=() seeds=''
  # the toggled names and the sources are chosen by this version: php-config must be this slot's branch
  ver=$("$CMM_PHP_CONFIG" --version 2>/dev/null)
  mver=${ver%.*}
  vernum=$("$CMM_PHP_CONFIG" --vernum 2>/dev/null)
  [[ "$(php_slot_branch "$ver")" = "$CMM_PHP_SLOT" && "$vernum" =~ ^[0-9]+$ ]] || { php_slot_fail "$CMM_PHP_CONFIG reports '$ver', not a PHP release of slot $CMM_PHP_SLOT"; return 1; }
  read -ra toks <<< "$req"
  if [[ "${toks[0]:-}" = @toggles ]]; then
    strict=n
    # the names after @toggles had their <name>.ini when the parent looked: phpslot's own
    seeds=" ${toks[*]:1} "
    toks=( $(php_slot_ext_toggled "$vernum") "${toks[@]:1}" )
  fi
  # names phpslot builds only (the slot's list may be a hand-edited registry), in build order
  for e in "${toks[@]}"; do
    [[ " $PHP_SLOT_EXTS " = *" $e "* ]] || { php_slot_fail "PHP slot $CMM_PHP_SLOT: '$e' in its extension list is not a PECL extension phpslot builds"; return 1; }
  done
  req=" ${toks[*]} "
  for e in $PHP_SLOT_EXTS; do
    [[ "$req" = *" $e "* ]] && want+="${want:+ }$e"
  done
  ext_dir=$(php_slot_ext_dir) || return 1
  if [[ "$strict" = n && -f "$slot_reg" ]]; then
    # on a registered slot, a module with no <name>.ini that is in the extension dir or loads
    # (from another ini, maybe by an absolute path) was built some other way: it is not
    # phpslot's, so a best-effort build leaves it alone rather than replace or drop it (a new
    # slot's prefix holds only what phpslot put there)
    req=$want want=''
    for e in $req; do
      if [[ "$seeds" != *" $e "* && ! -e "$CONFIGSCANDIR/$e.ini" && ! -e "$CONFIGSCANDIR/$e.ini.missing-so" ]]; then
        rc=0
        [[ -e "$ext_dir/$e.so" ]] || { "$CMM_PHP_PREFIX/bin/php" -r 'exit(extension_loaded($argv[1]) ? 0 : 3);' -- "$(php_slot_ext_module "$e")" >/dev/null 2>&1; rc=$?; }
        if [[ "$rc" -eq 0 ]]; then
          cecho "phpslot: PHP slot $CMM_PHP_SLOT: $e is there but was not built by phpslot (there is no $e.ini): left as it is. To have phpslot build $e instead, delete its .so and the ini line that loads it, then run: centmin-cli.sh phpslot ext $CMM_PHP_SLOT add $e" $boldyellow
          continue
        elif [[ "$rc" -ne 3 ]]; then
          php_slot_fail "PHP slot $CMM_PHP_SLOT: could not check whether $e is already loaded ($CMM_PHP_PREFIX/bin/php exited with status $rc)"
          return 1
        fi
      fi
      want+="${want:+ }$e"
    done
  fi
  # an extension with no release for this PHP yet (the menu 5 installers skip it the same way):
  # a best-effort build says so and goes on. One in the slot's own list, or one that already has
  # its <name>.ini (built by hand on a slot registered before phpslot built extensions), is never
  # deleted for it: the build stops, the slot is put back, and phpslot ext remove takes it out
  for e in $want; do
    why=$(php_slot_ext_unsupported "$e" "$vernum" "$mver") || continue
    what=$(php_slot_ext_inifile "$CONFIGSCANDIR" "$e") || what=''
    if [[ "$strict" = y || -n "$what" ]]; then
      php_slot_fail "PHP slot $CMM_PHP_SLOT: $why${what:+, but $what is there}: take it out with: centmin-cli.sh phpslot ext $CMM_PHP_SLOT remove $e, then run this again"
      return 1
    fi
    echo "PHP slot $CMM_PHP_SLOT: $why"
    want=" $want "; want=${want/ $e / }; want=${want# }; want=${want% }
  done
  # the wanted extensions are rebuilt against this PHP; a phpslot extension (one with its
  # <name>.ini) a best-effort build no longer wants goes with its .so. A .so that another ini
  # loads, with no <name>.ini, is not phpslot's and stays (the parent keeps copies to restore on
  # failure). A strict build's list is the slot's record: a <name>.ini of a name not in it was
  # added by hand after phpslot last built (phpslot took its own out then), so it stays too.
  # PHP 8.3 and older build imap in: an imap.ini there is never phpslot's
  for e in $PHP_SLOT_EXTS; do
    [[ "$e" = imap ]] && (( vernum < 80400 )) && continue
    if [[ " $want " = *" $e "* ]]; then
      rm -f "$CONFIGSCANDIR/$e.ini" "$CONFIGSCANDIR/$e.ini.missing-so" || return 1
    elif [[ -e "$CONFIGSCANDIR/$e.ini" || -e "$CONFIGSCANDIR/$e.ini.missing-so" ]]; then
      if [[ "$strict" = y ]]; then
        echo "PHP slot $CMM_PHP_SLOT: $e.ini is not in the slot's EXTENSIONS list: left as it is (centmin-cli.sh phpslot ext $CMM_PHP_SLOT add $e makes phpslot build it)"
        continue
      fi
      rm -f "$CONFIGSCANDIR/$e.ini" "$CONFIGSCANDIR/$e.ini.missing-so" "$ext_dir/$e.so" || return 1
    fi
  done
  # what the installers read: this PHP's version (a menu 5 build of 8.4 or 8.6 uses the
  # redis git source), the PECL source path rather than PIE, a build dir of the slot's
  # own (emptied every run, so a truncated download or a stale clone never carries over),
  # and only the toggles of the extensions wanted here
  local PHPMUVER=$mver PHPMVER=$mver PHPCURRENTVER=$mver REDIS_PHPCURRENTVER=$mver PHPVER_ID=$vernum
  local REDISPHP_GIT=$REDISPHP_GIT PHPREDIS_IGBINARY=$PHPREDIS_IGBINARY PHP_PIE_INSTALL=n
  local DIR_TMP="${DIR_TMP:-/svr-setup}/phpslot$CMM_PHP_SLOT-ext"
  local IGBINARY_INSTALL=n PHPREDIS=n PHP_MEMCACHE=n PHP_MEMCACHED=n PHPIMAGICK=n PHPMAILPARSE=n PHPIMAP=n PHPTIMEZONEDB=n
  local PHPMONGODB=n PHPSWOOLE=n PHPZOPFLI=n PHP_BROTLI=n PHP_LZFOUR=n PHP_LZF=n PHP_ZSTD=n PHP_MCRYPTPECL=n PHPIONCUBE=n
  rm -rf "$DIR_TMP" || return 1
  if [[ -z "$want" ]]; then
    echo "PHP slot $CMM_PHP_SLOT: no PECL extensions to build"
    return 0
  fi
  mkdir -p "$DIR_TMP" || return 1
  echo "PHP slot $CMM_PHP_SLOT: building PECL extensions: $want"
  [[ "$mver" != 8.4 && "$mver" != 8.6 ]] || REDISPHP_GIT=y
  [[ " $want " = *" igbinary "* ]] || PHPREDIS_IGBINARY=n
  for e in $want; do
    case "$e" in
      igbinary) IGBINARY_INSTALL=y ;;
      redis) PHPREDIS=y ;;
      memcache) PHP_MEMCACHE=y ;;
      memcached) PHP_MEMCACHED=y ;;
      imagick) PHPIMAGICK=y ;;
      mailparse) PHPMAILPARSE=y ;;
      imap) PHPIMAP=y ;;
      timezonedb) PHPTIMEZONEDB=y ;;
      mongodb) PHPMONGODB=y ;;
      swoole) PHPSWOOLE=y ;;
      zopfli) PHPZOPFLI=y ;;
      brotli) PHP_BROTLI=y ;;
      lz4) PHP_LZFOUR=y ;;
      lzf) PHP_LZF=y ;;
      zstd) PHP_ZSTD=y ;;
      mcrypt) PHP_MCRYPTPECL=y ;;
      ioncube) PHPIONCUBE=y ;;
    esac
  done
  for e in $want; do
    # each installer runs in a subshell: a download helper's exit then ends only that
    # installer, and its cd and the globals it sets stay there
    case "$e" in
      igbinary) ( funct_igbinaryinstall ) ;;
      redis) ( redisinstall ) ;;
      # one installer builds memcache and memcached
      memcache) ( funct_memcachedreinstall ) ;;
      memcached) [[ " $want " = *" memcache "* ]] || ( funct_memcachedreinstall ) ;;
      imagick) ( imagickinstall ) ;;
      mailparse) ( mailparseinstall ) ;;
      imap) ( phpimap_pecl_install ) ;;
      timezonedb) ( phptimezonedb_install ) ;;
      mongodb) ( mongodbinstall ) ;;
      swoole) ( swooleinstall ) ;;
      zopfli) ( zopfliinstall ) ;;
      brotli) ( php_ext_brotli ) ;;
      lz4) ( php_ext_lzfour ) ;;
      lzf) ( php_ext_lzf ) ;;
      zstd) ( php_ext_zstd ) ;;
      mcrypt) ( php_slot_mcrypt "$mver" ) ;;
      ioncube) ( php_slot_addon "$CM_INSTALLDIR/addons/ioncube.sh" ) ;;
    esac && continue
    what=$e
    [[ "$e" != memcache || " $want " != *" memcached "* ]] || what=memcache/memcached
    # timezonedb only refreshes PHP's built-in timezone data: optional, as for the primary
    # (php_timezonedb_optional), so a pecl.php.net outage never blocks a slot upgrade
    [[ "$strict" = n || "$e" = timezonedb ]] || { php_slot_fail "PHP slot $CMM_PHP_SLOT: the $what extension build failed"; return 1; }
    cecho "phpslot: PHP slot $CMM_PHP_SLOT: the $what extension build failed (see above)" $boldyellow
    case "$e" in
      # the shared installer builds memcache first: with no memcache.ini, memcache failed and
      # memcached was never tried, so it gets a run of its own (in a slot the installer deletes
      # no ini it was not asked for). With memcache.ini, memcached was tried and failed
      memcache)
        if [[ " $want " = *" memcached "* && ! -f "$CONFIGSCANDIR/memcache.ini" && ! -f "$CONFIGSCANDIR/memcached.ini" ]]; then
          ( PHP_MEMCACHE=n; funct_memcachedreinstall ) || cecho "phpslot: PHP slot $CMM_PHP_SLOT: the memcached extension build failed (see above)" $boldyellow
        fi ;;
      memcached) ;;
      # one extension per installer: a failed one is left out even if it loads (redis that
      # failed its igbinary serializer check); redis must not retry a failed igbinary
      *) failed+=" $e"
         [[ "$e" != igbinary ]] || IGBINARY_INSTALL=n PHPREDIS_IGBINARY=n ;;
    esac
  done
  # php-fpm -n -v in the parent's health check loads no ini: check each extension loads here.
  # Status 3 is "not loaded"; any other failure means php itself did not run
  for e in $want; do
    out=''
    if [[ " $failed " != *" $e "* && -f "$CONFIGSCANDIR/$e.ini" ]]; then
      out=$("$CMM_PHP_PREFIX/bin/php" -r 'exit(extension_loaded($argv[1]) ? 0 : 3);' -- "$(php_slot_ext_module "$e")" 2>&1); rc=$?
      if [[ "$rc" -eq 0 ]]; then
        built+="${built:+ }$e"
        continue
      elif [[ "$rc" -ne 3 ]]; then
        php_slot_fail "PHP slot $CMM_PHP_SLOT: could not check that $e loads ($CMM_PHP_PREFIX/bin/php exited with status $rc)${out:+: $out}"
        return 1
      fi
    fi
    # timezonedb stays in the slot's list, so the next upgrade or ext add tries it again
    if [[ "$strict" = y && "$e" = timezonedb ]]; then
      [[ -z "$out" ]] || echo "$out"
      rm -f "$CONFIGSCANDIR/$e.ini" "$ext_dir/$e.so" || return 1
      cecho "phpslot: PHP slot $CMM_PHP_SLOT: timezonedb is not built this time; PHP uses its built-in timezone data, and the next upgrade or ext add tries it again" $boldyellow
      skipped+="${skipped:+ }$e"
      continue
    fi
    # the slot's own list: an extension it had must not be dropped (a system library removed since)
    if [[ "$strict" = y ]]; then
      if [[ -f "$CONFIGSCANDIR/$e.ini" ]]; then
        php_slot_fail "PHP slot $CMM_PHP_SLOT: $e was built but does not load${out:+: $out}"
      else
        php_slot_fail "PHP slot $CMM_PHP_SLOT: $e was not built: see the reason above"
      fi
      return 1
    fi
    [[ -z "$out" ]] || echo "$out"
    php_slot_ext_drop "$e" "$ext_dir" || return 1
    skipped+="${skipped:+ }$e"
  done
  echo "PHP slot $CMM_PHP_SLOT: PECL extensions built: ${built:-none}${skipped:+; not built: $skipped (see above)}"
}

# phpslot ext remove: take one extension out without rebuilding the others (no compiler or
# download). Its ini goes first and PHP must then report it not loaded while its .so is still
# there (another ini loading that .so is found that way), then the .so goes. Every module that
# loaded before (a kept extension, one built by hand, a PHP module) must still load after; a
# kept extension (CMM_PHP_SLOT_EXTS) that did not load before is only reported, so two broken
# extensions never block each other's removal
php_slot_ext_remove_files() {
  local name=$1 e ext_dir rc before after m module
  for e in $PHP_SLOT_EXTS; do [[ "$name" = "$e" ]] && break; done
  [[ "$name" = "$e" ]] || { php_slot_fail "'$name' is not a PECL extension phpslot builds"; return 1; }
  module=$(php_slot_ext_module "$name")
  ext_dir=$(php_slot_ext_dir) || return 1
  before=$("$CMM_PHP_PREFIX/bin/php" -m 2>/dev/null) || { php_slot_fail "PHP slot $CMM_PHP_SLOT: could not list its loaded modules ($CMM_PHP_PREFIX/bin/php -m failed)"; return 1; }
  for e in ${CMM_PHP_SLOT_EXTS-}; do
    grep -qixF -- "$(php_slot_ext_module "$e")" <<< "$before" ||
      cecho "phpslot: PHP slot $CMM_PHP_SLOT: $e does not load now, before $name is removed: rebuild the slot with phpslot upgrade once its cause is fixed" $boldyellow
  done
  rm -f "$CONFIGSCANDIR/$name.ini" "$CONFIGSCANDIR/$name.ini.missing-so" || { php_slot_fail "PHP slot $CMM_PHP_SLOT: could not remove $name.ini"; return 1; }
  "$CMM_PHP_PREFIX/bin/php" -r 'exit(extension_loaded($argv[1]) ? 0 : 3);' -- "$module" >/dev/null 2>&1; rc=$?
  if [[ "$rc" -eq 0 ]]; then
    php_slot_fail "PHP slot $CMM_PHP_SLOT: $name still loads from another file in $CONFIGSCANDIR or $CMM_PHP_INI: remove that line first"
    return 1
  elif [[ "$rc" -ne 3 ]]; then
    php_slot_fail "PHP slot $CMM_PHP_SLOT: could not check that $name no longer loads ($CMM_PHP_PREFIX/bin/php exited with status $rc)"
    return 1
  fi
  rm -f "$ext_dir/$name.so" || { php_slot_fail "PHP slot $CMM_PHP_SLOT: could not remove $ext_dir/$name.so"; return 1; }
  after=$("$CMM_PHP_PREFIX/bin/php" -m 2>/dev/null) || { php_slot_fail "PHP slot $CMM_PHP_SLOT: $CMM_PHP_PREFIX/bin/php -m fails without $name"; return 1; }
  # php -m lists module names, one per line, under [PHP Modules] and [Zend Modules] headings;
  # a startup warning line is not a module. The ionCube loader is listed under both headings:
  # "ionCube Loader", and as a Zend extension "the ionCube PHP Loader", maybe followed by
  # " + ionCube24" or a " (...)" note
  local mre='^[A-Za-z0-9_][A-Za-z0-9_ .+()-]*$'
  while IFS= read -r m; do
    [[ "$m" =~ $mre && "${m,,}" != "${module,,}" ]] || continue
    [[ "$name" != ioncube || ! ( "${m,,}" = "the ioncube php loader" || "${m,,}" = "the ioncube php loader +"* || "${m,,}" = "the ioncube php loader ("* ) ]] || continue
    grep -qixF -- "$m" <<< "$after" ||
      { php_slot_fail "PHP slot $CMM_PHP_SLOT: $m no longer loads without $name: remove $m first"; return 1; }
  done <<< "$before"
  echo "PHP slot $CMM_PHP_SLOT: removed $name"
}

# funct_phpupgrade for phpslot ext: CMM_PHP_SLOT_EXTONLY=y rebuilds only the slot's PECL
# extensions (its PHP build stays as it is) with the compiler setup menu 5 uses;
# "remove NAME" takes one out without a rebuild
php_slot_ext_only() {
  [[ -x "$CMM_PHP_CONFIG" && -x "$CMM_PHP_PREFIX/sbin/php-fpm" ]] || { php_slot_fail "slot $CMM_PHP_SLOT is not installed in $CMM_PHP_PREFIX"; return 1; }
  case "$CMM_PHP_SLOT_EXTONLY" in
    y)
      check_devtoolset_php
      enable_devtoolset "$CLANG_PHP" || return $?
      # phpslot ext skips ccacheinstall, and each installer's enable_devtoolset sets CC="ccache
      # gcc" again: with no ccache installed, a pass-through ccache goes first on PATH (under the
      # build dir: /tmp may be noexec). Made new each run, so a link left there is never followed
      if ! command -v ccache >/dev/null 2>&1; then
        local nocache="${DIR_TMP:-/svr-setup}/phpslot$CMM_PHP_SLOT-nocache"
        rm -rf "$nocache" && mkdir "$nocache" && printf '#!/bin/sh\nexec "$@"\n' > "$nocache/ccache" && chmod 755 "$nocache/ccache" ||
          { php_slot_fail "could not set up a build without ccache in $nocache"; return 1; }
        export PATH="$nocache:$PATH"
      fi
      php_upgrade_stage=install
      # no orphan-ini sweep here: it can rename an administrator's zz-*.ini whole
      php_slot_extensions || return $?
      strip_php_extensions || return $? ;;
    'remove '*)
      php_upgrade_stage=install
      php_slot_ext_remove_files "${CMM_PHP_SLOT_EXTONLY#remove }" || return $? ;;
    *) php_slot_fail "unknown CMM_PHP_SLOT_EXTONLY '$CMM_PHP_SLOT_EXTONLY'"; return 1 ;;
  esac
  "$CMM_PHP_PREFIX/sbin/php-fpm" -t -y "$CMM_PHPFPM_CONF" || return $?
  php_upgrade_stage=installed
  echo "PHP slot $CMM_PHP_SLOT: extensions installed in $CMM_PHP_PREFIX; phpslot restarts $CMM_PHPFPM_UNIT next"
}
