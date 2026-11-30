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
#
# Never enable nftables.service on these servers: stopping or reloading it
# runs 'nft flush ruleset', which removes fail2ban's bans and CSF's rules.
###########################################################
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"

CONFIGSCANBASE='/etc/centminmod'
F2B_SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/config/fail2ban"
F2B_ETC='/etc/fail2ban'
F2B_MARKER='# Managed by Centmin Mod tools/fail2ban.sh'
F2B_LOG='/var/log/centminmod-fail2ban.log'
F2B_JAILS='nginx-limit-req'
F2B_FILES="$F2B_ETC/jail.d/centminmod.conf $F2B_ETC/jail.d/centminmod-ignoreip.local $F2B_ETC/fail2ban.d/centminmod.conf"
NGX_CONF='/usr/local/nginx/conf'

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
    err "found fail2ban installed by the old centminmod-fail2ban script, left as is: $(echo "$legacy" | tr '\n' ' ')"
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

case "$1" in
  install)
    do_ensure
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
    echo "Usage: $0 {install|ensure [cmupdate]|status|uninstall}"
    exit 1
    ;;
esac
