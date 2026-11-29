# PHP-FPM version slots: extra PHP versions beside the primary PHP, built by the
# same source compile as centmin.sh menu 5 and run as their own PHP-FPM service.
#
#   centmin-cli.sh phpslot add X.Y.Z [--force]      build a new slot
#   centmin-cli.sh phpslot upgrade X.Y.Z [--force]  rebuild an existing slot
#   centmin-cli.sh phpslot list                     show slots and their state
#   centmin-cli.sh phpslot remove XY                remove a slot no site uses
#
# Slot XY (PHP X.Y) lives in /usr/local/phpXY with its own ini scan dir
# /etc/centminmod/phpXY.d and runs as phpXY-fpm.service on 127.0.0.1:90XY.
# The build is a child `centmin-cli.sh phpupgrade X.Y.Z` run with CMM_PHP_SLOT=XY:
# the hooks in inc/php_upgrade.inc, inc/php_configure.inc and the other PHP build
# files call the php_slot_* functions below and skip what belongs to the primary.

PHP_SLOT_REG_DIR=/etc/centminmod/php-slots
PHP_SLOT_LOCK=/run/centminmod-phpslot.lock
PHP_SLOT_BRANCHES='72 73 74 80 81 82 83 84 85 86'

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

# branches that build but have no tested slot build on this OS yet
php_slot_needs_force() {
  [[ "$CENTOS_EIGHT" = 8 && ( "$1" = 72 || "$1" = 73 ) ]] || [[ "$CENTOS_TEN" = 10 && "$1" = 74 ]]
}

php_slot_usage() {
  echo "Usage: $0 phpslot add X.Y.Z [--force] | upgrade X.Y.Z [--force] | list | remove XY"
  echo "  add      build PHP X.Y.Z as slot XY in /usr/local/phpXY, served on 127.0.0.1:90XY"
  echo "  upgrade  rebuild an existing slot with a newer X.Y.Z of the same branch"
  echo "  list     show every PHP slot and its state"
  echo "  remove   stop and delete slot XY; its php.ini, scan dir and php-fpm.conf are archived first"
}

# keep every slot port out of automatic source port use: a busy outgoing connection on
# 127.0.0.1:90XY would otherwise make the slot fail to start with EADDRINUSE
php_slot_ports_apply() {
  local conf=/etc/sysctl.d/99-centminmod-phpslots.conf tmp f p t old cur val n seen=' ' keep=() want=()
  for f in "$PHP_SLOT_REG_DIR"/[0-9][0-9].conf; do
    [[ -f "$f" ]] || continue
    p=$(awk -F= '$1 == "PORT" {print $2}' "$f")
    [[ "$p" =~ ^90[0-9]{2}$ ]] && want+=("$p")
  done
  old=$(sed -n 's/^# phpslot ports:[[:space:]]*//p' "$conf" 2>/dev/null)
  cur=$(tr ',' ' ' < /proc/sys/net/ipv4/ip_local_reserved_ports)
  # the kernel joins adjacent ports into ranges (9080-9081): split ranges in the slot
  # port space, so a removed slot's port can be dropped on its own
  for t in $cur; do
    if [[ "$t" =~ ^(90[0-9]{2})-(90[0-9]{2})$ ]] && (( 10#${BASH_REMATCH[1]} > 9005 )); then
      for (( n = 10#${BASH_REMATCH[1]}; n <= 10#${BASH_REMATCH[2]}; n++ )); do val+=" $n"; done
    else
      val+=" $t"
    fi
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
      "# phpslot ports: ${want[*]}" "net.ipv4.ip_local_reserved_ports = $val" > "$tmp" || { rm -f "$tmp"; return 1; }
    chmod 0644 "$tmp" && mv -f "$tmp" "$conf" && sysctl -q -p "$conf" >/dev/null
  else
    rm -f "$conf"
    sysctl -q -w "net.ipv4.ip_local_reserved_ports=$val" >/dev/null
  fi
}

# after a library update: name each slot that can no longer load a library it links
php_slot_libs_check() {
  local f xy ver missing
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

php_slot_remove() {
  local arg=${1:-} xy users archive f
  if [[ "$arg" =~ ^[0-9]{2}$ ]]; then
    xy=$arg
  elif [[ "$arg" =~ ^([78])\.([0-9])(\.[0-9]+)?$ ]]; then
    xy=${BASH_REMATCH[1]}${BASH_REMATCH[2]}
  else
    php_slot_usage
    return 1
  fi
  php_slot_paths "$xy" || return 1
  if [[ ! -f "$slot_reg" && ! -f "$slot_prefix/.centminmod-phpslot" && ! -f "$slot_unitfile" ]]; then
    php_slot_fail "there is no PHP slot $xy"
    return 1
  fi
  php_slot_lock || return 1
  # a site still served by the slot would break: switch it back first
  users=$(grep -rlE "^[^#]*(include /usr/local/nginx/conf/php${xy}(-wpsc|-rediscache)?\.conf;|127\.0\.0\.1:${slot_port}[^0-9])" \
    /usr/local/nginx/conf/conf.d /usr/local/nginx/conf/wpincludes 2>/dev/null | grep -v '\.conf-[0-9]')
  if [[ -n "$users" ]]; then
    php_slot_fail "slot $xy still serves these nginx files; switch the sites back to the primary PHP first:"
    printf '  %s\n' $users >&2
    return 1
  fi
  mkdir -p "${CENTMINLOGDIR}/phpslot" || return 1
  archive="${CENTMINLOGDIR}/phpslot/php${xy}-removed-$(date +%Y%m%d-%H%M%S).tar.gz"
  tar czf "$archive" --ignore-failed-read "$slot_scandir" "$slot_conf" "$slot_ini" "$slot_reg" "$slot_unitfile" 2>/dev/null
  systemctl disable --now --quiet "$slot_unit" 2>/dev/null
  rm -f "$slot_unitfile" "$slot_logrotate"
  rm -rf "/etc/systemd/system/$slot_unit.service.d"
  systemctl daemon-reload
  [[ -f "$slot_prefix/.centminmod-phpslot" || -f "$slot_reg" ]] && rm -rf "$slot_prefix"
  rm -rf "$slot_scandir" "$slot_logdir"
  for f in /usr/local/nginx/conf/php${xy}.conf /usr/local/nginx/conf/php${xy}-wpsc.conf /usr/local/nginx/conf/php${xy}-rediscache.conf; do
    [[ -f "$f" ]] && head -1 "$f" | grep -q 'generated by centmin-cli.sh phpslot' && rm -f "$f"
  done
  rm -f "$slot_reg"
  php_slot_ports_apply
  php_libs_lock_warn
  php_slot_msg "slot $xy removed; its php.ini, scan dir and php-fpm.conf are in $archive"
}

# read-only checks, before any slot file is written or the child build starts
php_slot_admit() {
  local mode=$1 ver=$2 force=$3 xy min primary
  [[ "$(uname -m)" = x86_64 ]] || { php_slot_fail "PHP slots are supported on x86_64 only"; return 1; }
  min=$(php_slot_min_branch) || { php_slot_fail "PHP slots are supported on EL8, EL9 and EL10 only"; return 1; }
  command -v systemctl >/dev/null 2>&1 || { php_slot_fail "PHP slots need systemd"; return 1; }
  xy=$(php_slot_branch "$ver") || { php_slot_fail "'$ver' is not a stable PHP release number (X.Y.Z)"; return 1; }
  [[ " $PHP_SLOT_BRANCHES " = *" $xy "* ]] || { php_slot_fail "PHP ${ver%.*} is not a supported slot branch ($PHP_SLOT_BRANCHES)"; return 1; }
  if (( 10#$xy < 10#$min )); then
    php_slot_fail "PHP ${ver%.*} does not build on this OS: the lowest slot branch here is ${min:0:1}.${min:1:1}"
    return 1
  fi
  if php_slot_needs_force "$xy" && [[ "$force" != y ]]; then
    php_slot_fail "PHP ${ver%.*} slots are not build-tested on this OS yet; rerun with --force to build it anyway"
    return 1
  fi
  primary=$(/usr/local/bin/php-config --version 2>/dev/null | cut -d . -f1,2 | tr -d .)
  [[ "$primary" != "$xy" ]] || { php_slot_fail "PHP ${ver%.*} is the primary PHP version: upgrade it with centmin.sh menu 5"; return 1; }
  php_slot_paths "$xy" || return 1
  if [[ "$mode" = add ]]; then
    [[ ! -f "$slot_reg" ]] || { php_slot_fail "slot $xy already exists: use phpslot upgrade $ver"; return 1; }
    # a failed add leaves its prefix behind (with the marker), so a retry may reuse it
    if [[ -e "$slot_unitfile" ]] || [[ -e "$slot_prefix" && ! -f "$slot_prefix/.centminmod-phpslot" ]]; then
      php_slot_fail "$slot_prefix or $slot_unitfile already exists and was not made by phpslot"
      return 1
    fi
    if [[ -n "$(ss -ltnH "sport = :$slot_port" 2>/dev/null)" ]]; then
      php_slot_fail "port $slot_port is already in use"
      return 1
    fi
  else
    [[ -f "$slot_reg" ]] || { php_slot_fail "slot $xy does not exist: use phpslot add $ver"; return 1; }
  fi
  PHP_SLOT_ADMITTED=$xy
}

php_slot_lock() {
  exec {PHP_SLOT_LOCK_FD}>>"$PHP_SLOT_LOCK" || return 1
  flock -n "$PHP_SLOT_LOCK_FD" || { php_slot_fail "another phpslot command is running"; return 1; }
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
    CMM_PHPFPM_CONF="$slot_conf" phpfpm_children_auto
  fi
  # PHP-FPM workers run as nginx and write the pool logs
  for f in www-error www-slow www-php.error; do
    [[ -f "$slot_logdir/$f.log" ]] || { touch "$slot_logdir/$f.log" && chmod 0666 "$slot_logdir/$f.log"; } || return 1
  done
}

php_slot_render_unit() {
  local ver=$1 tmp extra=('Nice=-10')
  # the same container rule as tools/php-systemd.sh for the primary php-fpm.service
  if [[ -f /.dockerenv || -f /proc/user_beancounters ]] || systemd-detect-virt --container --quiet 2>/dev/null; then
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
      'ExecReload=/bin/kill -USR2 $MAINPID' 'KillSignal=SIGQUIT' 'KillMode=mixed' 'TimeoutStopSec=30' \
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

php_slot_write_registry() {
  local ver=$1 tmp added now
  now=$(date -u +%Y-%m-%dT%H:%M:%SZ)
  mkdir -p "$PHP_SLOT_REG_DIR" || return 1
  added=$(awk -F= '$1 == "ADDED" {print $2}' "$slot_reg" 2>/dev/null)
  tmp=$(mktemp "$PHP_SLOT_REG_DIR/.$slot_xy.XXXXXX") || return 1
  printf 'SLOT=%s\nVERSION=%s\nPORT=%s\nADDED=%s\nUPDATED=%s\n' \
    "$slot_xy" "$ver" "$slot_port" "${added:-$now}" "$now" > "$tmp" || { rm -f "$tmp"; return 1; }
  chmod 0644 "$tmp" && mv -f "$tmp" "$slot_reg"
}

# the running service must be this slot's binary at this version, listening on its port
php_slot_healthy() {
  local ver=$1 pid exe n
  for (( n = 0; n < 20; n++ )); do
    [[ -n "$(ss -ltnH "sport = :$slot_port" 2>/dev/null)" ]] && break
    sleep 0.5
  done
  systemctl is-active --quiet "$slot_unit" || { php_slot_fail "$slot_unit is not active"; return 1; }
  [[ -n "$(ss -ltnH "sport = :$slot_port" 2>/dev/null)" ]] || { php_slot_fail "nothing listens on 127.0.0.1:$slot_port"; return 1; }
  pid=$(systemctl show -p MainPID --value "$slot_unit")
  exe=$(readlink -f "/proc/$pid/exe" 2>/dev/null)
  [[ "$exe" = "$slot_prefix/sbin/php-fpm" ]] || { php_slot_fail "$slot_unit runs '$exe', not $slot_prefix/sbin/php-fpm"; return 1; }
  [[ "$("$slot_prefix/bin/php" -n -r 'echo PHP_VERSION;')" = "$ver" ]] || { php_slot_fail "$slot_prefix/bin/php is not PHP $ver"; return 1; }
}

# parent side, after the child build: install the service, start it and check it
php_slot_activate() {
  local mode=$1 ver=$2
  php_slot_render_unit "$ver" && php_slot_render_logrotate && systemctl daemon-reload || return 1
  if systemctl restart "$slot_unit" && php_slot_healthy "$ver"; then
    systemctl enable --quiet "$slot_unit" || return 1
    php_slot_write_registry "$ver" || return 1
    php_slot_ports_apply || php_slot_fail "could not reserve port $slot_port (net.ipv4.ip_local_reserved_ports)"
    # version lock the libraries every PHP links, this slot included
    php_libs_lock_warn
    return 0
  fi
  journalctl -u "$slot_unit" --no-pager -n 20 2>/dev/null
  if [[ "$mode" = add ]]; then
    systemctl disable --now --quiet "$slot_unit" 2>/dev/null
    rm -f "$slot_unitfile" "$slot_logrotate"
    systemctl daemon-reload
    php_slot_fail "slot $slot_xy did not start; its service was removed. Files stay in $slot_prefix for inspection"
  else
    php_slot_fail "slot $slot_xy did not start on PHP $ver; see the journal above"
  fi
  return 1
}

php_slot_build() {
  local mode=$1 ver=${2:-} force=n rc
  [[ "${3:-}" = --force ]] && force=y
  [[ -n "$ver" ]] || { php_slot_usage; return 1; }
  php_slot_admit "$mode" "$ver" "$force" || return 1
  php_slot_lock || return 1
  # another phpslot command may have finished while this one waited
  php_slot_admit "$mode" "$ver" "$force" || return 1
  php_slot_prepare || return 1
  php_slot_msg "building PHP $ver as slot $slot_xy in $slot_prefix"
  CMM_PHP_SLOT=$slot_xy CMM_PHP_SLOT_PREPARED=$slot_xy "$SCRIPT_DIR/centmin-cli.sh" phpupgrade "$ver"
  rc=$?
  if [[ "$rc" -ne 0 || ! -x "$slot_prefix/sbin/php-fpm" ]]; then
    [[ "$rc" -ne 0 ]] || rc=1
    php_slot_fail "the PHP $ver slot build failed (status $rc); see the PHP upgrade log in $CENTMINLOGDIR"
    [[ "$mode" = upgrade ]] && php_slot_fail "slot $slot_xy keeps running its previous PHP-FPM process"
    return "$rc"
  fi
  php_slot_activate "$mode" "$ver" || return 1
  php_slot_msg "PHP $ver slot $slot_xy is running as $slot_unit on 127.0.0.1:$slot_port"
  php_slot_msg "php.ini: $slot_ini, extra settings: $slot_scandir/zz-*.ini, logs: $slot_logdir"
}

php_slot_list() {
  local f xy ver state found=n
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
  # slot files left without a registry entry, for example by a failed add
  for f in /usr/local/php[0-9][0-9] /etc/systemd/system/php[0-9][0-9]-fpm.service; do
    [[ -e "$f" ]] || continue
    [[ "$f" =~ php([0-9]{2}) ]] && [[ ! -f "$PHP_SLOT_REG_DIR/${BASH_REMATCH[1]}.conf" ]] || continue
    found=y
    printf '%-5s %-10s %-6s %-10s %s\n' "${BASH_REMATCH[1]}" - - orphan "$f"
  done
  [[ "$found" = y ]] || echo "no PHP slots"
}

php_slot_main() {
  local cmd=${1:-}
  shift
  case "$cmd" in
    add|upgrade) php_slot_build "$cmd" "$@" ;;
    list) php_slot_list ;;
    remove) php_slot_remove "$@" ;;
    *) php_slot_usage; return 1 ;;
  esac
}

# ----------------------------------------------------------------------------
# child side: called from the menu 5 build code when CMM_PHP_SLOT is set

php_slot_check_scanbase() {
  # every slot path is fixed under /etc/centminmod and /usr/local/phpXY
  if [[ "$CONFIGSCANBASE" != /etc/centminmod ]] ||
     grep -Eqs '^[[:space:]]*(export[[:space:]]+)?CONFIGSCANBASE=' /etc/centminmod/custom_config.inc; then
    php_slot_fail "custom_config.inc changes CONFIGSCANBASE: PHP slots need the default /etc/centminmod"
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
  php_slot_check_scanbase || return 1
  php_slot_paths "$xy" || return 1
  [[ -f "$slot_conf" && -f "$slot_ini" && -d "$slot_scandir" ]] || { php_slot_fail "slot $xy files are missing"; return 1; }
  CMM_PHP_PREFIX=$slot_prefix
  CMM_PHP_CONFIG=$slot_prefix/bin/php-config
  CMM_PHP_INI=$slot_ini
  CMM_PHPFPM_CONF=$slot_conf
  CMM_PHPFPM_UNIT=$slot_unit
  export CONFIGSCANDIR=$slot_scandir
  # a caller's shell must not steer configure to other libraries or load another ini set
  unset OPENSSL_CFLAGS OPENSSL_LIBS CURL_CFLAGS CURL_LIBS PKG_CONFIG_PATH LD_LIBRARY_PATH \
    PHPRC PHP_INI_SCAN_DIR PHPENCHANTOPT EXTENSION_DIR UALL
  # bare php, php-config and phpize resolve to the slot once it is installed
  export PATH="$slot_prefix/bin:$slot_prefix/sbin:$PATH"
  set +h
  echo "PHP slot $xy: building PHP $ver into $slot_prefix, ini scan dir $slot_scandir"
}

# funct_phpconfigure, after its last custom_config.inc re-source
php_slot_force_toggles() {
  local bad
  export CONFIGSCANDIR=/etc/centminmod/php$CMM_PHP_SLOT.d
  # the slot is stripped at activation, and only if the build would strip the primary
  CMM_PHP_SLOT_STRIP=${CMM_PHP_SLOT_STRIP:-$STRIPPHP}
  # primary-only steps: replay/legacy PGO and BOLT, staged installs, site maintenance
  # mode, php.ini tuning, standalone fileinfo and the PECL Zend OPcache
  PHP_PGO=n PHP_PGO_ALWAYS=n PHP_PGO_TRAINER=legacy PHP_BOLT=n
  PHP_UPDATEMAINTENANCE=n FPM_PHPFPM_INSTALLDIR_ENABLE=n PHP_TUNING=n STRIPPHP=n
  PHPFINFO_STANDALONE=n ZOPCACHE_OVERRIDE=n
  [[ "$OPCACHEOPT" != ' --disable-opcache' ]] || OPCACHEOPT=''
  bad=$(grep -oE -- '--(prefix|exec-prefix|bindir|sbindir|libdir|libexecdir|includedir|datadir|datarootdir|mandir|sysconfdir|localstatedir|program-[a-z-]+|with-config-file-[a-z-]+|with-pear)([=[:space:]]|$)' <<< "$PHP_EXTRAOPTS" | head -1)
  if [[ -n "$bad" ]]; then
    php_slot_fail "PHP_EXTRAOPTS sets ${bad%%[=[:space:]]*}, which would install files outside the slot"
    return 1
  fi
  [[ -z "${EXTENSION_DIR:-}" ]] || { php_slot_fail "EXTENSION_DIR is set in the environment"; return 1; }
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
  if grep -q -- '--disable-opcache' "$build/config.nice" 2>/dev/null; then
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
