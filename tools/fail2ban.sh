#!/bin/bash
###########################################################
# Centmin Mod fail2ban: nftables bans for nginx
#
# Off by default. Opt in via /etc/centminmod/custom_config.inc:
#
#   FAIL2BAN_INSTALL='y'
#   FAIL2BAN_IGNOREIP='203.0.113.10 192.0.2.0/24'   (optional, never banned)
#
# then run: bash /usr/local/src/centminmod/tools/fail2ban.sh install
#
# WHAT IT SETS UP
# - EPEL's fail2ban-server package. Not the fail2ban meta package, which
#   pulls in firewalld and sendmail settings.
# - Bans in nftables sets in fail2ban's own inet table (f2b-table, input
#   hook priority -1) through fail2ban's nftables action. They apply before
#   CSF's iptables rules, survive csf -r and also work on firewalld hosts.
# - The nginx-limit-req jail on every vhost error log: an IP that nginx
#   limit_req rejected 5 times in 10 minutes is banned from ports 80 and 443
#   (TCP, and UDP for HTTP/3) for 1 hour, longer for repeat offenders, up to
#   1 week. nginx-http-auth is configured but left off, see
#   config/fail2ban/jail.d/centminmod.conf. All settings are in these
#   jails' own sections, so [DEFAULT] settings elsewhere do not change
#   them and they do not change other jails.
# - ignoreip for these two jails: localhost, the proxies nginx trusts for
#   real client IPs (set_real_ip_from in /usr/local/nginx/conf/cloudflare.conf
#   and cloudflare_customips.conf, i.e. Cloudflare's ranges) and
#   FAIL2BAN_IGNOREIP. An ignoreip in your own [DEFAULT] does not apply to
#   them. tools/csfcf.sh nginx and auto call 'ensure cmupdate' after a
#   valid download (unless nginx -t rejects the new cloudflare.conf), so
#   new Cloudflare ranges are ignored right away.
#
# Sites proxied through Cloudflare: visitors connect from Cloudflare's IPs,
# so a ban here only stops direct connections to this server. nginx also
# needs the cloudflare.conf include for the logs to show real visitor IPs.
#
# COMMANDS
#   install          install or repair, with output (same as ensure)
#   ensure           install or repair while FAIL2BAN_INSTALL='y'
#   ensure cmupdate  the same, quiet, and nothing at all while off
#   status           what is installed, jails and current bans
#   uninstall        remove the files this script manages and stop fail2ban
#                    when no other jail is left (needs FAIL2BAN_INSTALL='n');
#                    the fail2ban-server package stays installed
#   realip on        turn on the http-level cloudflare.conf include in
#                    nginx.conf so every vhost logs real visitor IPs (refuses
#                    when the incapsula.conf include is on; nginx -t gated)
#   realip off       turn that include off again
#   realip check     report the real IP setup and test that a forged
#                    X-Forwarded-For from an untrusted address is ignored
#                    (realip works without FAIL2BAN_INSTALL='y')
#   migrate --check  report an older centminmod-fail2ban source install:
#                    its files, jails, current bans and the csf.deny entries
#                    its jails added. Changes nothing; exits 1 when found
#
# Never enable nftables.service on these servers: stopping or reloading it
# runs 'nft flush ruleset', which removes fail2ban's bans and CSF's rules.
###########################################################
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"

CONFIGSCANBASE='/etc/centminmod'
# CDPATH= keeps an inherited CDPATH from making cd print a second path
F2B_TOOLS="$(CDPATH='' cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
F2B_SRC="$(CDPATH='' cd "$F2B_TOOLS/.." && pwd)/config/fail2ban"
F2B_ETC='/etc/fail2ban'
F2B_MARKER='# Managed by Centmin Mod tools/fail2ban.sh'
F2B_LOG='/var/log/centminmod-fail2ban.log'
F2B_JAILS='nginx-limit-req'
# every jail section in config/fail2ban/jail.d/centminmod.conf
F2B_SECTIONS='nginx-limit-req nginx-http-auth'
F2B_FILES="$F2B_ETC/jail.d/centminmod.conf $F2B_ETC/jail.d/centminmod-ignoreip.local $F2B_ETC/fail2ban.d/centminmod.conf"
# set when managed files changed or a reload failed, cleared once fail2ban
# has loaded them; /run is emptied on reboot, when fail2ban starts fresh
F2B_PENDING='/run/centminmod-fail2ban.reload-pending'
NGX_CONF='/usr/local/nginx/conf'
NGX_MAIN="$NGX_CONF/nginx.conf"
CF_INC_RE='include /usr/local/nginx/conf/cloudflare\.conf;'

FAIL2BAN_INSTALL='n'
FAIL2BAN_IGNOREIP=''
# CRLF line endings would turn 'y' into 'y\r': source such a file with the
# line-end CRs stripped, without rewriting it (status and migrate --check
# change nothing)
cmm_conf="${CONFIGSCANBASE}/custom_config.inc"
if [ -f "$cmm_conf" ]; then
  if grep -q $'\r' "$cmm_conf" 2>/dev/null; then
    . <(sed 's/\r$//' "$cmm_conf")
  else
    . "$cmm_conf"
  fi
fi
unset cmm_conf

QUIET=n
say() { [[ "$QUIET" = y ]] || echo "$*"; }
log() { echo "$(date '+%F %T') $*" >> "$F2B_LOG" 2>/dev/null; say "$*"; }
err() { echo "$(date '+%F %T') error: $*" >> "$F2B_LOG" 2>/dev/null; echo "error: $*" >&2; }

el_major() {
  local v
  v=$(. /etc/os-release 2>/dev/null; echo "${VERSION_ID%%.*}")
  echo "${v:-0}"
}

# Signs of fail2ban installed from source by the old centminmod-fail2ban
# script (setup.py into /usr/local, its own unit and csfdeny action).
legacy_found() {
  local f
  for f in /usr/local/bin/fail2ban-server /usr/local/bin/fail2ban-client /etc/systemd/system/fail2ban.service.d/pythonpath.conf; do
    [ -e "$f" ] && echo "$f"
  done
  for f in /usr/lib/systemd/system/fail2ban.service "$F2B_ETC/action.d/csfdeny.conf"; do
    [ -e "$f" ] && ! rpm -qf "$f" >/dev/null 2>&1 && echo "$f (not from a package)"
  done
  ls -d /usr/local/lib*/python3*/site-packages/fail2ban /usr/local/lib*/python3*/site-packages/fail2ban-* 2>/dev/null
}

# The rules fail2ban's nftables action will add, checked by the kernel
# without applying them (nft -c), so a kernel or container without
# nf_tables support fails here and not after fail2ban is running.
nft_preflight() {
  local out
  command -v nft >/dev/null 2>&1 || { err "nft not found"; return 1; }
  out=$(nft -c -f - 2>&1 <<'NFT'
add table inet f2b-cmm-preflight
add chain inet f2b-cmm-preflight f2b-chain { type filter hook input priority -1 ; }
add set inet f2b-cmm-preflight addr-set-t { type ipv4_addr ; }
add set inet f2b-cmm-preflight addr6-set-t { type ipv6_addr ; }
add rule inet f2b-cmm-preflight f2b-chain tcp dport { http,https } ip saddr @addr-set-t reject
add rule inet f2b-cmm-preflight f2b-chain udp dport { http,https } ip saddr @addr-set-t reject
add rule inet f2b-cmm-preflight f2b-chain tcp dport { http,https } ip6 saddr @addr6-set-t reject
add rule inet f2b-cmm-preflight f2b-chain udp dport { http,https } ip6 saddr @addr6-set-t reject
add element inet f2b-cmm-preflight addr-set-t { 192.0.2.1 }
add element inet f2b-cmm-preflight addr6-set-t { 2001:db8::1 }
NFT
) || {
    err "this kernel does not accept fail2ban's nftables rules (nft -c): $(echo "$out" | head -3 | tr '\n' ' ')"
    return 1
  }
}

ignoreip_list() {
  local w
  for w in $FAIL2BAN_IGNOREIP; do
    ipcalc -c "$w" >/dev/null 2>&1 || err "FAIL2BAN_IGNOREIP entry '$w' is not an IP address or CIDR, skipped"
  done
  {
    echo 127.0.0.1/8
    echo ::1
    sed -n 's/^[[:space:]]*set_real_ip_from[[:space:]]\{1,\}\([^;[:space:]]\{1,\}\);.*/\1/p' \
      "$NGX_CONF/cloudflare.conf" "$NGX_CONF/cloudflare_customips.conf" 2>/dev/null
    for w in $FAIL2BAN_IGNOREIP; do echo "$w"; done
  } | while read -r w; do
    # skips unix: and hostnames as well as typos
    ipcalc -c "$w" >/dev/null 2>&1 && echo "$w"
  done | awk '!seen[$0]++' | tr '\n' ' ' | sed 's/ $//'
}

ignoreip_file() {
  local list j
  list=$(ignoreip_list)
  # every entry passes ipcalc -c, so a broken ipcalc would empty the list
  case " $list " in
    *' 127.0.0.1/8 '*) ;;
    *) err "ipcalc -c rejected 127.0.0.1/8, so the ignore list would be empty. Check the ipcalc package: rpm -V ipcalc"; return 1 ;;
  esac
  echo "$F2B_MARKER: install and ensure rebuild this"
  echo "# file from localhost, the set_real_ip_from entries in"
  echo "# $NGX_CONF/cloudflare.conf and cloudflare_customips.conf, and"
  echo "# FAIL2BAN_IGNOREIP in ${CONFIGSCANBASE}/custom_config.inc."
  echo "# It sets ignoreip for the managed jails only: your other jails keep"
  echo "# their own, and an ignoreip in your [DEFAULT] does not apply here."
  for j in $F2B_SECTIONS; do
    echo
    echo "[$j]"
    echo "ignoreip = $list"
  done
}

# put_file SRC DEST: write DEST when it differs, never replacing a file
# this script does not manage. Sets CHANGED=y when it wrote.
put_file() {
  local src=$1 dst=$2 tmp
  if [ -f "$dst" ] && ! grep -qF "$F2B_MARKER" "$dst"; then
    err "$dst exists and is not managed by tools/fail2ban.sh, left unchanged"
    return 1
  fi
  [ -f "$dst" ] && cmp -s "$src" "$dst" && return 0
  mkdir -p "${dst%/*}"
  # fail2ban reads only *.conf and *.local, so the dot-prefixed temp file
  # is never picked up half written
  tmp=$(mktemp "${dst%/*}/.${dst##*/}.XXXXXX") || { err "could not create a temp file in ${dst%/*}"; return 1; }
  if cat "$src" > "$tmp" && chmod 0644 "$tmp" && mv -f "$tmp" "$dst"; then
    CHANGED=y
    log "wrote $dst"
  else
    rm -f "$tmp"
    err "could not write $dst"
    return 1
  fi
}

NFTSVC_WARN="nftables.service is enabled or running: stopping or reloading it runs 'nft flush ruleset', which removes fail2ban's bans and CSF's rules. Disable it: systemctl disable nftables"
nftables_service_on() {
  systemctl is-enabled --quiet nftables 2>/dev/null || systemctl is-active --quiet nftables 2>/dev/null
}

# one ensure or uninstall at a time (cmupdate, the csfcf.sh cron and a
# manual run); held until the script exits
take_lock() {
  exec 9>/run/centminmod-fail2ban.lock || { err "could not open /run/centminmod-fail2ban.lock"; return 1; }
  flock -w 120 9 || { err "another tools/fail2ban.sh run held /run/centminmod-fail2ban.lock for 120 seconds, try again later"; return 1; }
}

do_ensure() {
  local mode=$1 legacy tmpd out i
  if [[ "$FAIL2BAN_INSTALL" != [yY] ]]; then
    [[ "$mode" = cmupdate ]] && return 0
    err "FAIL2BAN_INSTALL is not 'y'. Set FAIL2BAN_INSTALL='y' in ${CONFIGSCANBASE}/custom_config.inc first"
    return 1
  fi
  [[ "$(id -u)" -eq 0 ]] || { err "run as root"; return 1; }
  [[ "$(el_major)" -ge 8 ]] || { err "needs EL8 or newer"; return 1; }
  take_lock || return 1
  legacy=$(legacy_found)
  if [ -n "$legacy" ]; then
    err "found fail2ban installed by the old centminmod-fail2ban script, left as is: $(echo "$legacy" | tr '\n' ' ' | sed 's/ $//'). Details: bash $0 migrate --check"
    return 1
  fi
  [ -d "$F2B_SRC" ] || { err "$F2B_SRC not found"; return 1; }
  # check every destination before installing or writing anything, so the
  # three files are always published together
  for i in $F2B_FILES; do
    if [ -e "$i" ] && ! grep -qF "$F2B_MARKER" "$i"; then
      err "$i exists and is not managed by tools/fail2ban.sh, nothing changed"
      return 1
    fi
  done
  for i in nftables ipcalc; do
    if ! rpm -q "$i" >/dev/null 2>&1; then
      log "installing $i"
      dnf -y -q install "$i" >/dev/null || { err "dnf install $i failed"; return 1; }
    fi
  done
  nft_preflight || return 1
  if ! rpm -q fail2ban-server >/dev/null 2>&1; then
    [ -f /etc/yum.repos.d/epel.repo ] || { err "EPEL repo not found (/etc/yum.repos.d/epel.repo)"; return 1; }
    log "installing fail2ban-server from EPEL"
    dnf -y -q --enablerepo=epel install fail2ban-server >/dev/null || { err "dnf install fail2ban-server failed"; return 1; }
  fi

  # stage the managed files in a copy of /etc/fail2ban and test that
  # config before changing anything. -L copies what symlinks point to, so
  # writing the managed files into the copy can never write through a
  # symlink into the real config or anywhere else
  tmpd=$(mktemp -d "${TMPDIR:-/tmp}/cmm-fail2ban.XXXXXX") || { err "mktemp failed"; return 1; }
  cp -RL "$F2B_ETC/." "$tmpd/" && mkdir -p "$tmpd/jail.d" "$tmpd/fail2ban.d" \
    && cp "$F2B_SRC/jail.d/centminmod.conf" "$tmpd/jail.d/centminmod.conf" \
    && cp "$F2B_SRC/fail2ban.d/centminmod.conf" "$tmpd/fail2ban.d/centminmod.conf" \
    && ignoreip_file > "$tmpd/jail.d/centminmod-ignoreip.local" || {
      rm -rf "$tmpd"
      err "could not stage the fail2ban config in $tmpd"
      return 1
    }
  if ! out=$(fail2ban-client -c "$tmpd" -t 2>&1); then
    rm -rf "$tmpd"
    err "fail2ban config test failed, nothing changed: $(echo "$out" | tail -3 | tr '\n' ' ')"
    return 1
  fi
  CHANGED=n
  put_file "$tmpd/jail.d/centminmod.conf" "$F2B_ETC/jail.d/centminmod.conf" \
    && put_file "$tmpd/fail2ban.d/centminmod.conf" "$F2B_ETC/fail2ban.d/centminmod.conf" \
    && put_file "$tmpd/jail.d/centminmod-ignoreip.local" "$F2B_ETC/jail.d/centminmod-ignoreip.local"
  i=$?
  rm -rf "$tmpd"
  # remembered until fail2ban has loaded the new files, so a run that finds
  # them already in place still reloads after an earlier failure
  [[ "$CHANGED" = y ]] && : > "$F2B_PENDING"
  [ "$i" -eq 0 ] || return 1

  systemctl is-enabled --quiet fail2ban || systemctl enable fail2ban >/dev/null 2>&1
  if systemctl is-active --quiet fail2ban; then
    if [ -e "$F2B_PENDING" ]; then
      if fail2ban-client reload >/dev/null 2>&1; then
        rm -f "$F2B_PENDING"
        log "reloaded fail2ban"
      else
        err "fail2ban-client reload failed, the next ensure tries again. See /var/log/fail2ban.log"
        return 1
      fi
    fi
  else
    systemctl start fail2ban || { err "systemctl start fail2ban failed"; return 1; }
    rm -f "$F2B_PENDING"
    log "started fail2ban"
  fi
  for i in $(seq 1 15); do
    fail2ban-client ping >/dev/null 2>&1 && break
    sleep 1
  done
  for i in $F2B_JAILS; do
    if ! fail2ban-client status "$i" >/dev/null 2>&1; then
      # a jail stopped by hand starts again with a reload
      fail2ban-client reload >/dev/null 2>&1
      fail2ban-client status "$i" >/dev/null 2>&1 || { err "jail $i is not running, see /var/log/fail2ban.log"; return 1; }
    fi
  done
  nftables_service_on && err "$NFTSVC_WARN"
  say "fail2ban is running with jails: $F2B_JAILS (bash $0 status for details)"
}

do_uninstall() {
  local f n out tmpd
  # only an explicit 'n': a typo must not count as turned off
  if [[ "$FAIL2BAN_INSTALL" != [nN] ]]; then
    err "set FAIL2BAN_INSTALL='n' in ${CONFIGSCANBASE}/custom_config.inc first (it is '$FAIL2BAN_INSTALL'), or the next cmupdate installs it again"
    return 1
  fi
  [[ "$(id -u)" -eq 0 ]] || { err "run as root"; return 1; }
  take_lock || return 1
  if command -v fail2ban-client >/dev/null 2>&1; then
    # the config must still load without the managed files, or fail2ban
    # would not start again; also count the jails left, read without the
    # server: fail2ban is only stopped when this positively finds none
    tmpd=$(mktemp -d "${TMPDIR:-/tmp}/cmm-fail2ban.XXXXXX") || { err "mktemp failed"; return 1; }
    if ! cp -RL "$F2B_ETC/." "$tmpd/"; then
      rm -rf "$tmpd"
      err "could not copy $F2B_ETC to test it, nothing removed"
      return 1
    fi
    for f in $F2B_FILES; do
      [ -f "$f" ] && grep -qF "$F2B_MARKER" "$f" && rm -f "$tmpd/${f#"$F2B_ETC"/}"
    done
    if ! out=$(fail2ban-client -c "$tmpd" -d 2>&1); then
      rm -rf "$tmpd"
      err "the fail2ban config does not load without the managed files, nothing removed: $(echo "$out" | tail -2 | tr '\n' ' '). A jail you keep enabled whose ignoreip uses %(known/ignoreip)s needs them: remove that first"
      return 1
    fi
    n=$(printf '%s\n' "$out" | grep -c "^\['add', '")
    # -d accepts missing log files: fail2ban keeps running for the jails
    # left only when the full test passes too
    if [ "$n" -gt 0 ] && ! out=$(fail2ban-client -c "$tmpd" -t 2>&1); then
      rm -rf "$tmpd"
      err "the fail2ban config test fails without the managed files, nothing removed: $(echo "$out" | tail -2 | tr '\n' ' '). Fix the jail it names (often a log file that no longer exists), then run uninstall again"
      return 1
    fi
    rm -rf "$tmpd"
  fi
  for f in $F2B_FILES; do
    if [ -f "$f" ] && grep -qF "$F2B_MARKER" "$f"; then
      rm -f "$f" || { err "could not remove $f"; return 1; }
      log "removed $f"
      # a later run reloads even after this one stopped early
      : > "$F2B_PENDING"
    fi
  done
  if ! command -v fail2ban-client >/dev/null 2>&1; then
    rm -f "$F2B_PENDING"
    say "fail2ban-client not found, the fail2ban-server package is not installed"
    return 0
  fi
  if [ "$n" -eq 0 ]; then
    if systemctl is-active --quiet fail2ban; then
      systemctl stop fail2ban || { err "systemctl stop fail2ban failed"; return 1; }
      log "stopped fail2ban (no jails left)"
    fi
    if systemctl is-enabled --quiet fail2ban 2>/dev/null; then
      systemctl disable fail2ban >/dev/null 2>&1 || { err "systemctl disable fail2ban failed"; return 1; }
      log "disabled fail2ban (no jails left)"
    fi
    rm -f "$F2B_PENDING"
    say "The fail2ban-server package is still installed. Remove it with: dnf remove fail2ban-server"
  else
    if [ -e "$F2B_PENDING" ] && systemctl is-active --quiet fail2ban; then
      fail2ban-client reload >/dev/null 2>&1 || { err "fail2ban-client reload failed, see /var/log/fail2ban.log"; return 1; }
      log "reloaded fail2ban"
    fi
    rm -f "$F2B_PENDING"
    log "fail2ban keeps $n other jail(s)"
  fi
}

do_status() {
  local f j legacy en
  echo "FAIL2BAN_INSTALL='$FAIL2BAN_INSTALL'"
  echo "packages: $(rpm -q fail2ban-server nftables 2>&1 | tr '\n' ' ')"
  en=$(systemctl is-enabled fail2ban 2>/dev/null)
  echo "fail2ban.service: ${en:-not installed} / $(systemctl is-active fail2ban 2>/dev/null)"
  for f in $F2B_FILES; do
    if [ ! -f "$f" ]; then
      echo "missing:      $f"
    elif grep -qF "$F2B_MARKER" "$f"; then
      echo "managed file: $f"
    else
      echo "not managed:  $f (no '$F2B_MARKER' line, install and ensure refuse to replace it)"
    fi
  done
  legacy=$(legacy_found)
  [ -n "$legacy" ] && echo "legacy source install found: $(echo "$legacy" | tr '\n' ' ')"
  nftables_service_on && echo "warning: $NFTSVC_WARN"
  if [[ "$FAIL2BAN_INSTALL" = [yY] ]] && ! systemctl is-active --quiet fail2ban; then
    echo "warning: fail2ban is not running. EPEL's fail2ban.service is PartOf=firewalld.service,"
    echo "  so stopping firewalld also stops it. Start it with: bash $0 ensure"
  fi
  if fail2ban-client ping >/dev/null 2>&1; then
    fail2ban-client status
    for j in $(fail2ban-client status 2>/dev/null | sed -n 's/.*Jail list:[[:space:]]*//p' | tr ',' ' '); do
      echo
      fail2ban-client status "$j"
      echo "  bans with end times:"
      fail2ban-client get "$j" banip --with-time 2>/dev/null | sed 's/^/    /'
    done
  fi
  if nft list table inet f2b-table >/dev/null 2>&1; then
    echo
    echo "nftables table inet f2b-table:"
    nft list table inet f2b-table | sed 's/^/  /'
  fi
}

###########################################################
# older centminmod-fail2ban source installs

# jails of the old centminmod-fail2ban repository whose filters do not
# compile, match nothing in Centmin Mod's log formats, match successful
# requests or can be steered to ban another IP
legacy_bad_jail() {
  case "${1%-main}" in
    nginx-common|nginx-w00tw00t|nginx-conn-limit|nginx-auth|nginx-xmlrpc|nginx-401|nginx-403|nginx-404|nginx-log4j|wordpress-pingback|wordpress-comment|wordpress-auth|shells) return 0 ;;
  esac
  return 1
}

do_migrate_check() {
  local legacy f n j line en
  legacy=$(legacy_found)
  if [ -z "$legacy" ]; then
    echo "No older centminmod-fail2ban install found."
    rpm -q fail2ban-server >/dev/null 2>&1 && echo "fail2ban comes from a package: $(rpm -q fail2ban-server)"
    return 0
  fi
  [[ "$(id -u)" -eq 0 ]] || echo "note: run as root for a complete report"
  echo "Older centminmod-fail2ban install found: fail2ban built from source into /usr/local."
  echo "This report changes nothing."
  echo
  echo "Files of the source install (not from any package):"
  for f in /usr/local/bin/fail2ban-client /usr/local/bin/fail2ban-server /usr/local/bin/fail2ban-regex \
           /usr/local/bin/fail2ban-testcases /usr/local/bin/fail2ban-python \
           /usr/local/lib*/python3*/site-packages/fail2ban /usr/local/lib*/python3*/site-packages/fail2ban-* \
           /usr/lib/systemd/system/fail2ban.service /etc/systemd/system/fail2ban.service.d/pythonpath.conf \
           /usr/lib/tmpfiles.d/fail2ban.conf /etc/logrotate.d/fail2ban /etc/init.d/fail2ban; do
    [ -e "$f" ] || continue
    rpm -qf "$f" >/dev/null 2>&1 && continue
    echo "  $f"
  done
  echo
  en=$(systemctl is-enabled fail2ban 2>/dev/null)
  echo "fail2ban.service: ${en:-not installed} / $(systemctl is-active fail2ban 2>/dev/null)"
  f=$(systemctl show -p ExecStart --value fail2ban 2>/dev/null | sed -n 's/.*path=\([^ ;]*\).*/\1/p')
  [ -n "$f" ] && echo "  runs $f"
  if [ -f "$F2B_ETC/jail.local" ]; then
    echo
    echo "Jails enabled in $F2B_ETC/jail.local:"
    for j in $(awk '{ sub(/\r$/, "") } /^\[/ { s = $0; gsub(/[][]/, "", s); next } /^[[:space:]]*enabled[[:space:]]*=[[:space:]]*(true|yes|1)[[:space:]]*$/ { print s }' "$F2B_ETC/jail.local" | sort -u); do
      line="  $j"
      legacy_bad_jail "$j" && line="$line (known problem filter, do not reuse)"
      echo "$line"
    done
    echo "  'action = csfdeny' lines (jails banning through CSF): $(grep -cE '^[[:space:]]*action[[:space:]]*=[[:space:]]*csfdeny' "$F2B_ETC/jail.local")"
  fi
  for f in csfdeny abuseipdb cloudflare cloudflaretoken; do
    [ -f "$F2B_ETC/action.d/$f.conf" ] && ! rpm -qf "$F2B_ETC/action.d/$f.conf" >/dev/null 2>&1 && echo "  custom action: $F2B_ETC/action.d/$f.conf"
  done
  if fail2ban-client ping >/dev/null 2>&1; then
    echo
    echo "Running jails and current bans:"
    for j in $(fail2ban-client status 2>/dev/null | sed -n 's/.*Jail list:[[:space:]]*//p' | tr ',' ' '); do
      n=$(fail2ban-client status "$j" 2>/dev/null | sed -n 's/.*Currently banned:[[:space:]]*//p')
      echo "  $j: ${n:-?} banned"
    done
  fi
  if [ -f /etc/csf/csf.deny ]; then
    n=$(grep -c 'Added by Fail2Ban' /etc/csf/csf.deny)
    echo
    echo "/etc/csf/csf.deny: $n entries added by the old jails. They stay after fail2ban is removed;"
    echo "  remove the ones you no longer want with: csf -dr <ip>"
    [ "$n" -gt 0 ] && grep 'Added by Fail2Ban' /etc/csf/csf.deny | head -5 | sed 's/^/  /'
  fi
  echo
  echo "To move to tools/fail2ban.sh, back up and remove the old install first, then set"
  echo "FAIL2BAN_INSTALL='y' and run: bash $0 install"
  echo "Steps: $(cd "$F2B_TOOLS/.." && pwd)/guides/fail2ban-nginx.md, section"
  echo "'Older centminmod-fail2ban Installs'. (migrate --apply is not available yet.)"
  return 1
}

###########################################################
# real visitor IPs for sites behind Cloudflare

# ngx_http_inc NAME [on|off]: the 'include /usr/local/nginx/conf/NAME;' line
# directly in nginx.conf's http {} block, not one inside a server {} or
# other block. Without a second argument it prints on, off (commented out)
# or missing. With one, it prints nginx.conf with the first such line turned
# on or off, but only a line that holds nothing else (a trailing comment is
# fine): a shared line is left alone, and the caller's state check catches
# it. NAME is a regex, so write cloudflare[.]conf.
ngx_http_inc() {
  awk -v name="$1" -v want="${2:-}" '
    BEGIN { inc = "include[ \t]+/usr/local/nginx/conf/" name "[ \t]*;"; state = "missing" }
    {
      line = $0
      l = line; sub(/\r$/, "", l)
      if (depth == 1 && blk[1] == "http") {
        if (l ~ ("^[ \t]*" inc)) {
          state = "on"
          if (want == "off" && !done && l ~ ("^[ \t]*" inc "[ \t]*(#.*)?$")) { sub(/^[ \t]*/, "&#", line); done = 1 }
        } else if (l ~ ("^[ \t]*#[ \t]*" inc)) {
          if (state != "on") state = "off"
          if (want == "on" && !done && l ~ ("^[ \t]*#[ \t]*" inc "[ \t]*(#.*)?$")) { sub(/#[ \t]*/, "", line); done = 1 }
        }
      }
      # track the block nesting, ignoring quoted strings and comments: each
      # "{" opens a block named by the first word of its own statement,
      # which may start on an earlier line ("http" then "{")
      code = l
      gsub(/"[^"]*"/, "", code)
      gsub(/\047[^\047]*\047/, "", code)
      sub(/#.*/, "", code)
      n = length(code)
      for (i = 1; i <= n; i++) {
        c = substr(code, i, 1)
        if (c == "{") {
          w = stmt; sub(/^[ \t]+/, "", w); sub(/[ \t].*/, "", w)
          depth++
          blk[depth] = w
          stmt = ""
        } else if (c == "}") {
          if (depth > 0) depth--
          stmt = ""
        } else if (c == ";") {
          stmt = ""
        } else {
          stmt = stmt c
        }
      }
      stmt = stmt " "
      if (want != "") print line
    }
    END { if (want == "") print state }
  ' "$NGX_MAIN"
}

# on, off or missing: the http-level cloudflare.conf include in nginx.conf
realip_state() {
  [ -f "$NGX_MAIN" ] || { echo missing; return; }
  ngx_http_inc 'cloudflare[.]conf'
}

incapsula_on() {
  [ -f "$NGX_MAIN" ] && [ "$(ngx_http_inc 'incapsula[.]conf')" = on ]
}

refresh_cron_note() {
  if ! crontab -l 2>/dev/null | grep -q 'csfcf\.sh' && ! grep -qs 'csfcf\.sh' /etc/cron.d/*; then
    echo "note: no cron job refreshes $NGX_CONF/cloudflare.conf on this server (CSF installs"
    echo "  one). To add one: echo '22 */12 * * * root bash $F2B_TOOLS/csfcf.sh nginx >/dev/null 2>&1' > /etc/cron.d/centminmod-cfips"
  fi
}

# realip_set on|off: edit the http-level include line, keep the change only
# when it took and nginx -t passes, then reload nginx
realip_set() {
  local want=$1 state bak new n
  [[ "$(id -u)" -eq 0 ]] || { err "run as root"; return 1; }
  [ -f "$NGX_MAIN" ] || { err "$NGX_MAIN not found"; return 1; }
  if [[ "$want" = on ]] && incapsula_on; then
    err "the incapsula.conf include is on in the http {} block of $NGX_MAIN and also sets the real IP header. Use only one of the two"
    return 1
  fi
  state=$(realip_state)
  if [ "$state" = missing ]; then
    err "no cloudflare.conf include line in the http {} block of $NGX_MAIN. Add 'include /usr/local/nginx/conf/cloudflare.conf;' there yourself, on a line of its own"
    return 1
  fi
  if [[ "$want" = on ]]; then
    # refresh the ranges first; csfcf.sh keeps the current file when the
    # download fails
    bash "$F2B_TOOLS/csfcf.sh" nginx >/dev/null 2>&1 || say "warning: csfcf.sh nginx reported a problem (run it to see it), using $NGX_CONF/cloudflare.conf as it is now"
    n=$(grep -c '^set_real_ip_from ' "$NGX_CONF/cloudflare.conf" 2>/dev/null)
    if [ "${n:-0}" -lt 10 ]; then
      err "$NGX_CONF/cloudflare.conf has ${n:-0} set_real_ip_from lines, expected Cloudflare's ranges. Run: bash $F2B_TOOLS/csfcf.sh nginx"
      return 1
    fi
    # the copy installed with nginx lacks this include, but the fail2ban
    # ignore list reads cloudflare_customips.conf: nginx must trust it too
    if ! grep -Eq '^[[:space:]]*include[[:space:]]+/usr/local/nginx/conf/cloudflare_customips\.conf;' "$NGX_CONF/cloudflare.conf"; then
      err "$NGX_CONF/cloudflare.conf does not include cloudflare_customips.conf, so it was never refreshed. Run: bash $F2B_TOOLS/csfcf.sh nginx"
      return 1
    fi
  fi
  if [ "$state" = "$want" ]; then
    say "the cloudflare.conf include is already $want in the http {} block of $NGX_MAIN"
    # reload anyway: an earlier run may have changed nginx.conf and then
    # failed to reload
    if ! nginx -t >/dev/null 2>&1 || ! service nginx reload >/dev/null 2>&1; then
      err "nginx -t or the nginx reload failed (run nginx -t for details)"
      return 1
    fi
    [[ "$want" = on ]] && refresh_cron_note
    return 0
  fi
  # an nginx -t error that is already there would be blamed on the include
  if ! nginx -t >/dev/null 2>&1; then
    err "nginx -t already fails before any change (run nginx -t), $NGX_MAIN left unchanged"
    return 1
  fi
  bak=$(mktemp "$NGX_CONF/.nginx.conf.XXXXXX") && cp -p "$NGX_MAIN" "$bak" || { err "could not back up $NGX_MAIN"; return 1; }
  new=$(mktemp "$NGX_CONF/.nginx.conf.XXXXXX") || { rm -f "$bak"; err "mktemp in $NGX_CONF failed"; return 1; }
  if ! { ngx_http_inc 'cloudflare[.]conf' "$want" > "$new" && cat "$new" > "$NGX_MAIN" && cmp -s "$new" "$NGX_MAIN"; }; then
    rm -f "$new"
    cat "$bak" > "$NGX_MAIN"
    rm -f "$bak"
    err "could not write $NGX_MAIN, file restored"
    return 1
  fi
  if [ "$(realip_state)" != "$want" ]; then
    rm -f "$new"
    cat "$bak" > "$NGX_MAIN"
    rm -f "$bak"
    err "could not turn the cloudflare.conf include $want in $NGX_MAIN (it must be on a line of its own), file restored"
    return 1
  fi
  rm -f "$new"
  if ! nginx -t >/dev/null 2>&1; then
    cat "$bak" > "$NGX_MAIN"
    rm -f "$bak"
    err "nginx -t failed with the cloudflare.conf include $want, $NGX_MAIN restored (run nginx -t for details)"
    return 1
  fi
  rm -f "$bak"
  if ! service nginx reload >/dev/null 2>&1; then
    err "turned the cloudflare.conf include $want in $NGX_MAIN, but the nginx reload failed: nginx uses it from its next successful reload or restart"
    return 1
  fi
  log "turned the cloudflare.conf include $want in $NGX_MAIN and reloaded nginx"
  if [[ "$want" = on ]]; then
    refresh_cron_note
  else
    n=$(grep -lE "^[[:space:]]*$CF_INC_RE" "$NGX_CONF"/conf.d/*.conf 2>/dev/null | wc -l)
    [ "$n" -gt 0 ] && say "note: $n vhost config file(s) in $NGX_CONF/conf.d still include cloudflare.conf themselves"
  fi
  return 0
}

realip_check() {
  local cf=$NGX_CONF/cloudflare.conf ip w marker line client extra
  echo "http-level cloudflare.conf include in $NGX_MAIN: $(realip_state)"
  echo "vhost config files including it: $(grep -lE "^[[:space:]]*$CF_INC_RE" "$NGX_CONF"/conf.d/*.conf 2>/dev/null | wc -l)"
  incapsula_on && echo "warning: the incapsula.conf include is also on in $NGX_MAIN"
  if [ -f "$cf" ]; then
    echo "$cf: $(grep -cE '^set_real_ip_from [0-9.]+/' "$cf") IPv4 and $(grep -cE '^set_real_ip_from [0-9A-Fa-f:]+:' "$cf") IPv6 ranges, $(grep -E '^real_ip_header' "$cf"), updated $(date -r "$cf" '+%F %T')"
  else
    echo "$cf: missing, run: bash $F2B_TOOLS/csfcf.sh nginx"
  fi
  refresh_cron_note
  # addresses nginx trusts beyond Cloudflare's ranges, across the whole config
  extra=''
  for ip in $(nginx -T 2>/dev/null | sed -n 's/^[[:space:]]*set_real_ip_from[[:space:]]\{1,\}\([^;[:space:]]\{1,\}\);.*/\1/p' | sort -u); do
    grep -qxF "set_real_ip_from $ip;" "$cf" 2>/dev/null && continue
    extra="$extra $ip"
    case "$ip" in
      0.0.0.0/0|::/0|0.0.0.0/*|::/*) echo "DANGER: set_real_ip_from $ip trusts every client, any client can set its own logged IP" ;;
    esac
  done
  [ -n "$extra" ] && echo "also trusted (cloudflare_customips.conf or vhosts):$extra"
  # live test: a request from 127.0.0.1 with a forged X-Forwarded-For that
  # nginx rejects with 413 (body larger than client_max_body_size), which it
  # logs at error level with the client address after real IP processing
  marker="cmm-realip-check-$$-$RANDOM"
  curl -s -o /dev/null --max-time 5 -X POST -H 'Content-Length: 2000000000' -H 'X-Forwarded-For: 192.0.2.123' "http://127.0.0.1/$marker" >/dev/null 2>&1
  sleep 1
  line=$(grep -F "$marker" /var/log/nginx/localhost.error.log 2>/dev/null | tail -1)
  client=$(printf '%s\n' "$line" | sed -n 's/.*, client: \([^,]*\),.*/\1/p')
  case "$client" in
    127.0.0.1)
      echo "spoof test: OK, a forged X-Forwarded-For from 127.0.0.1 (not a trusted proxy) was ignored" ;;
    192.0.2.123)
      echo "spoof test: 127.0.0.1 is a trusted proxy, so the forged X-Forwarded-For was used. Fine for a local"
      echo "  proxy that appends the client to X-Forwarded-For; otherwise remove 127.0.0.1 from set_real_ip_from" ;;
    '')
      echo "spoof test: skipped, no matching line in /var/log/nginx/localhost.error.log" ;;
    *)
      echo "spoof test: nginx logged client $client for the test request" ;;
  esac
}

case "$1" in
  install)
    do_ensure
    ;;
  realip)
    case "$2" in
      on|off) realip_set "$2" ;;
      check) realip_check ;;
      *) echo "Usage: $0 realip {on|off|check}"; exit 1 ;;
    esac
    ;;
  migrate)
    case "$2" in
      --check) do_migrate_check ;;
      *) echo "Usage: $0 migrate --check (migrate --apply is not available yet)"; exit 1 ;;
    esac
    ;;
  ensure)
    [[ "$2" = cmupdate ]] && QUIET=y
    do_ensure "$2"
    ;;
  status)
    do_status
    ;;
  uninstall)
    do_uninstall
    ;;
  *)
    echo "Usage: $0 {install|ensure [cmupdate]|status|uninstall|realip on|off|check|migrate --check}"
    exit 1
    ;;
esac
