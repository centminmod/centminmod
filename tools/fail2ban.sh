#!/bin/bash
###########################################################
# Centmin Mod fail2ban: nftables bans for nginx
#
# Off by default. Opt in via /etc/centminmod/custom_config.inc:
#
#   FAIL2BAN_INSTALL='y'
#   FAIL2BAN_IGNOREIP='203.0.113.10 198.51.100.0/24'   (optional, never banned)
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
#   config/fail2ban/jail.d/centminmod.conf.
# - ignoreip: localhost, the proxies nginx trusts for real client IPs
#   (set_real_ip_from in /usr/local/nginx/conf/cloudflare.conf and
#   cloudflare_customips.conf, i.e. Cloudflare's ranges) and FAIL2BAN_IGNOREIP.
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
F2B_TOOLS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
F2B_SRC="$(cd "$F2B_TOOLS/.." && pwd)/config/fail2ban"
F2B_ETC='/etc/fail2ban'
F2B_MARKER='# Managed by Centmin Mod tools/fail2ban.sh'
F2B_LOG='/var/log/centminmod-fail2ban.log'
F2B_JAILS='nginx-limit-req'
F2B_FILES="$F2B_ETC/jail.d/centminmod.conf $F2B_ETC/jail.d/centminmod-ignoreip.local $F2B_ETC/fail2ban.d/centminmod.conf"
NGX_CONF='/usr/local/nginx/conf'
NGX_MAIN="$NGX_CONF/nginx.conf"
CF_INC_RE='include /usr/local/nginx/conf/cloudflare\.conf;'

FAIL2BAN_INSTALL='n'
FAIL2BAN_IGNOREIP=''
if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
  . "${CONFIGSCANBASE}/custom_config.inc"
fi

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
  ls -d /usr/local/lib*/python3*/site-packages/fail2ban* 2>/dev/null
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
  echo "$F2B_MARKER: install and ensure rebuild this"
  echo "# file from localhost, the set_real_ip_from entries in"
  echo "# $NGX_CONF/cloudflare.conf and cloudflare_customips.conf, and"
  echo "# FAIL2BAN_IGNOREIP in ${CONFIGSCANBASE}/custom_config.inc."
  echo
  echo "[DEFAULT]"
  echo "ignoreip = $(ignoreip_list)"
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
  tmp=$(mktemp "${dst%/*}/.${dst##*/}.XXXXXX") || return 1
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

do_ensure() {
  local mode=$1 legacy tmpd out i
  if [[ "$FAIL2BAN_INSTALL" != [yY] ]]; then
    [[ "$mode" = cmupdate ]] && return 0
    err "FAIL2BAN_INSTALL is not 'y'. Set FAIL2BAN_INSTALL='y' in ${CONFIGSCANBASE}/custom_config.inc first"
    return 1
  fi
  [[ "$(id -u)" -eq 0 ]] || { err "run as root"; return 1; }
  [[ "$(el_major)" -ge 8 ]] || { err "needs EL8 or newer"; return 1; }
  legacy=$(legacy_found)
  if [ -n "$legacy" ]; then
    err "found fail2ban installed by the old centminmod-fail2ban script, left as is: $(echo "$legacy" | tr '\n' ' ' | sed 's/ $//'). Details: bash $0 migrate --check"
    return 1
  fi
  [ -d "$F2B_SRC" ] || { err "$F2B_SRC not found"; return 1; }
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
  # config before changing anything
  tmpd=$(mktemp -d "${TMPDIR:-/tmp}/cmm-fail2ban.XXXXXX") || { err "mktemp failed"; return 1; }
  cp -a "$F2B_ETC/." "$tmpd/" && mkdir -p "$tmpd/jail.d" "$tmpd/fail2ban.d" \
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
  [ "$i" -eq 0 ] || return 1

  systemctl is-enabled --quiet fail2ban || systemctl enable fail2ban >/dev/null 2>&1
  if systemctl is-active --quiet fail2ban; then
    if [[ "$CHANGED" = y ]]; then
      fail2ban-client reload >/dev/null 2>&1 && log "reloaded fail2ban" || err "fail2ban-client reload failed"
    fi
  else
    systemctl start fail2ban && log "started fail2ban" || { err "systemctl start fail2ban failed"; return 1; }
  fi
  for i in $(seq 1 15); do
    fail2ban-client ping >/dev/null 2>&1 && break
    sleep 1
  done
  for i in $F2B_JAILS; do
    fail2ban-client status "$i" >/dev/null 2>&1 || { err "jail $i is not running, see /var/log/fail2ban.log"; return 1; }
  done
  nftables_service_on && err "$NFTSVC_WARN"
  say "fail2ban is running with jails: $F2B_JAILS (bash $0 status for details)"
}

do_uninstall() {
  local f n
  if [[ "$FAIL2BAN_INSTALL" = [yY] ]]; then
    err "set FAIL2BAN_INSTALL='n' in ${CONFIGSCANBASE}/custom_config.inc first, or the next cmupdate installs it again"
    return 1
  fi
  [[ "$(id -u)" -eq 0 ]] || { err "run as root"; return 1; }
  for f in $F2B_FILES; do
    if [ -f "$f" ] && grep -qF "$F2B_MARKER" "$f"; then
      rm -f "$f" && log "removed $f"
    fi
  done
  if systemctl is-active --quiet fail2ban; then
    fail2ban-client reload >/dev/null 2>&1
    n=$(fail2ban-client status 2>/dev/null | sed -n 's/.*Number of jail:[[:space:]]*//p')
    if [ "${n:-0}" -eq 0 ]; then
      systemctl stop fail2ban
      systemctl disable fail2ban >/dev/null 2>&1
      log "stopped and disabled fail2ban (no jails left)"
    else
      log "fail2ban keeps running for $n other jail(s)"
    fi
  fi
  say "The fail2ban-server package is still installed. Remove it with: dnf remove fail2ban-server"
}

do_status() {
  local f j legacy en
  echo "FAIL2BAN_INSTALL='$FAIL2BAN_INSTALL'"
  echo "packages: $(rpm -q fail2ban-server nftables 2>&1 | tr '\n' ' ')"
  en=$(systemctl is-enabled fail2ban 2>/dev/null)
  echo "fail2ban.service: ${en:-not installed} / $(systemctl is-active fail2ban 2>/dev/null)"
  for f in $F2B_FILES; do
    if [ -f "$f" ]; then echo "managed file: $f"; else echo "missing:      $f"; fi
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
  for f in /usr/local/bin/fail2ban-* /usr/local/lib*/python3*/site-packages/fail2ban* \
           /usr/lib/systemd/system/fail2ban.service /etc/systemd/system/fail2ban.service.d \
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
    echo "  jails banning through CSF (csfdeny action): $(grep -cE '^[[:space:]]*action[[:space:]]*=[[:space:]]*csfdeny' "$F2B_ETC/jail.local")"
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

# on, off or missing: the http-level cloudflare.conf include in nginx.conf
realip_state() {
  if grep -Eq "^[[:space:]]*$CF_INC_RE" "$NGX_MAIN" 2>/dev/null; then
    echo on
  elif grep -Eq "^[[:space:]]*#[[:space:]]*$CF_INC_RE" "$NGX_MAIN" 2>/dev/null; then
    echo off
  else
    echo missing
  fi
}

incapsula_on() {
  grep -Eq '^[[:space:]]*include /usr/local/nginx/conf/incapsula\.conf;' "$NGX_MAIN" 2>/dev/null
}

refresh_cron_note() {
  if ! crontab -l 2>/dev/null | grep -q 'csfcf\.sh' && ! grep -qs 'csfcf\.sh' /etc/cron.d/*; then
    echo "note: no cron job refreshes $NGX_CONF/cloudflare.conf on this server (CSF installs"
    echo "  one). To add one: echo '22 */12 * * * root bash $F2B_TOOLS/csfcf.sh nginx >/dev/null 2>&1' > /etc/cron.d/centminmod-cfips"
  fi
}

# realip_set on|off: edit the include line, keep the change only when
# nginx -t passes, then reload nginx
realip_set() {
  local want=$1 bak n
  [[ "$(id -u)" -eq 0 ]] || { err "run as root"; return 1; }
  [ -f "$NGX_MAIN" ] || { err "$NGX_MAIN not found"; return 1; }
  case "$(realip_state)" in
    "$want")
      say "the cloudflare.conf include is already $want in $NGX_MAIN"
      [[ "$want" = on ]] && refresh_cron_note
      return 0
      ;;
    missing)
      err "no cloudflare.conf include line in $NGX_MAIN. Add 'include /usr/local/nginx/conf/cloudflare.conf;' to its http {} block yourself"
      return 1
      ;;
  esac
  if [[ "$want" = on ]]; then
    if incapsula_on; then
      err "the incapsula.conf include is on in $NGX_MAIN and also sets the real IP header, cloudflare.conf left off"
      return 1
    fi
    # refresh the ranges first; csfcf.sh keeps the current file when the
    # download fails
    bash "$F2B_TOOLS/csfcf.sh" nginx >/dev/null 2>&1 || say "warning: could not refresh $NGX_CONF/cloudflare.conf, using the current copy"
    n=$(grep -c '^set_real_ip_from ' "$NGX_CONF/cloudflare.conf" 2>/dev/null)
    if [ "${n:-0}" -lt 10 ]; then
      err "$NGX_CONF/cloudflare.conf has ${n:-0} set_real_ip_from lines, expected Cloudflare's ranges. Run: bash $F2B_TOOLS/csfcf.sh nginx"
      return 1
    fi
  fi
  bak=$(mktemp "$NGX_CONF/.nginx.conf.XXXXXX") && cp -p "$NGX_MAIN" "$bak" || { err "could not back up $NGX_MAIN"; return 1; }
  if [[ "$want" = on ]]; then
    sed -i -E "s|^([[:space:]]*)#[[:space:]]*($CF_INC_RE)|\1\2|" "$NGX_MAIN"
  else
    sed -i -E "s|^([[:space:]]*)($CF_INC_RE)|\1#\2|" "$NGX_MAIN"
  fi
  if ! nginx -t >/dev/null 2>&1; then
    cat "$bak" > "$NGX_MAIN"
    rm -f "$bak"
    err "nginx -t failed with the cloudflare.conf include $want, $NGX_MAIN restored (run nginx -t for details)"
    return 1
  fi
  rm -f "$bak"
  service nginx reload >/dev/null 2>&1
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
