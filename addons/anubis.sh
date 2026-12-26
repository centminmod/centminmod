#!/bin/bash
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
######################################################
# Anubis proof-of-work bot challenge for nginx (auth_request subrequest mode)
# https://github.com/TecharoHQ/anubis
# written by George Liu (eva2000) centminmod.com
######################################################
# Optional addon, never run automatically. Installs the upstream Anubis x86_64
# RPM and runs one instance, anubis@centminmod, listening on 127.0.0.1 only:
#   /etc/anubis/centminmod.env               upstream default.env with BIND,
#                                            METRICS_BIND, TARGET=" " (subrequest
#                                            mode), POLICY_FNAME and a persistent
#                                            ED25519_PRIVATE_KEY_HEX (mode 0600)
#   /etc/anubis/centminmod.botPolicies.yaml  upstream botPolicies.yaml with
#                                            status_codes DENY: 403 (nginx treats
#                                            the upstream DENY: 200 as a pass)
#   /usr/local/nginx/conf/anubis.conf        helper locations, once per server {}
#   /usr/local/nginx/conf/anubis_check.conf  auth_request lines, server {} or
#                                            chosen locations
# Existing files are never overwritten, so local edits survive a reinstall,
# with three exceptions: a policy whose status_codes DENY is 2xx or missing gets
# DENY: 403, an anubis.conf without the auth_basic password prompt fix or the page
# address fix gets those lines (previous files kept as .bak-<date>), and an
# anubis.conf identical to the shipped one gets the port from BIND in the env file.
# nginx needs the auth_request module: NGINX_AUTHREQ='y' in
# /etc/centminmod/custom_config.inc, then a centmin.sh menu 4 nginx rebuild. It also
# needs the set-misc module, which Centmin Mod builds by default.
#
# usage:
#   addons/anubis.sh install    install or upgrade the RPM, write config once, (re)start
#   addons/anubis.sh status     package, service, check endpoint, nginx modules, vhost includes
#   addons/anubis.sh uninstall  stop and remove the RPM, refused while a vhost includes anubis*.conf
######################################################
DT=$(date +"%d%m%y-%H%M%S")
CENTMINLOGDIR='/root/centminlogs'
DIR_TMP='/svr-setup'
CONFIGSCANBASE='/etc/centminmod'

ANUBIS_VER_DEFAULT='1.29.1'
# sha256 of the default version's x86_64 RPM, an ANUBIS_VER without a known sha256
# skips the check
ANUBIS_RPM_SHA256_DEFAULT='126b2e1d04fbff3bd8ed9d9d9a03cee7e946bfaf5f6819b4b65f2ab98dbc85f5'
ANUBIS_VER="$ANUBIS_VER_DEFAULT"
ANUBIS_INSTANCE='centminmod'
ANUBIS_PORT='8923'
# upstream default 9090 is also Cockpit's port
ANUBIS_METRICS_PORT='8924'
######################################################
# Setup Colours
boldgreen='\E[1;32;40m'
boldyellow='\E[1;33;40m'
boldred='\E[1;31;40m'

Reset="tput sgr0"      #  Reset text attributes to normal
                       #+ without clearing screen.

cecho ()                     # Coloured-echo.
                             # Argument $1 = message
                             # Argument $2 = color
{
message=$1
color=$2
echo -e "$color$message" ; $Reset 2>/dev/null
return
}
######################################################
# ANUBIS_VER, ANUBIS_PORT and ANUBIS_METRICS_PORT can be set persistently
if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
  source "${CONFIGSCANBASE}/custom_config.inc"
fi

ANUBIS_RPM="anubis-${ANUBIS_VER}-1.x86_64.rpm"
ANUBIS_RPM_URL="https://github.com/TecharoHQ/anubis/releases/download/v${ANUBIS_VER}/${ANUBIS_RPM}"
case "$ANUBIS_VER" in
  "$ANUBIS_VER_DEFAULT" ) ANUBIS_RPM_SHA256="$ANUBIS_RPM_SHA256_DEFAULT" ;;
  # previous default
  1.28.2 ) ANUBIS_RPM_SHA256='62fa6e9d66480b70f24e14655a17589f2a83e81c9015fc698c4d9492777cb52e' ;;
  * ) ANUBIS_RPM_SHA256='' ;;
esac
ANUBIS_ENV="/etc/anubis/${ANUBIS_INSTANCE}.env"
ANUBIS_POLICY="/etc/anubis/${ANUBIS_INSTANCE}.botPolicies.yaml"
ANUBIS_SERVICE="anubis@${ANUBIS_INSTANCE}"
ANUBIS_NGXCONF='/usr/local/nginx/conf/anubis.conf'
SCRIPT_DIR=$(readlink -f "$(dirname "$0")")
CM_INSTALLDIR=$(dirname "$SCRIPT_DIR")

if [ ! -d "$CENTMINLOGDIR" ]; then
  mkdir -p "$CENTMINLOGDIR"
fi

anubis_precheck() {
  if [[ "$(id -u)" -ne '0' ]]; then
    cecho "run as root" $boldred
    return 1
  fi
  if [[ "$(uname -m)" != 'x86_64' ]]; then
    cecho "Anubis addon supports x86_64 only" $boldred
    return 1
  fi
  if [[ ! -d /etc/systemd/system ]] || ! command -v dnf >/dev/null 2>&1; then
    cecho "Anubis addon needs EL8, EL9 or EL10 (systemd and dnf)" $boldred
    return 1
  fi
  return 0
}

anubis_rpm_ok() {
  # non-empty RPM file and, for a version with a known sha256, that sha256
  [[ -s "$1" ]] || return 1
  rpm -qp "$1" >/dev/null 2>&1 || return 1
  if [ -n "$ANUBIS_RPM_SHA256" ]; then
    [[ "$(sha256sum "$1" | awk '{print $1}')" = "$ANUBIS_RPM_SHA256" ]] || return 1
  fi
  return 0
}

anubis_bind_port() {
  # port of the env file's BIND line, with or without quotes
  awk -F ':' '/^BIND=/ { p = $NF } END { gsub(/["\047[:space:]]/, "", p); print p }' "$ANUBIS_ENV" 2>/dev/null
}

anubis_env_set() {
  # anubis_env_set <key> <value>: replace an existing KEY= line or append one
  if grep -q "^${1}=" "$ANUBIS_ENV"; then
    sed -i "s|^${1}=.*|${1}=${2}|" "$ANUBIS_ENV"
  else
    echo "${1}=${2}" >> "$ANUBIS_ENV"
  fi
}

# status_codes DENY lines in the YAML forms a hand edit can leave: optional
# quotes, any spacing after the colon and a trailing comment. _2XX_ANY also
# catches a 2xx followed by anything else, for the final check.
ANUBIS_DENY_2XX_RE="^[[:space:]]*DENY:[[:space:]]*[\"']?2[0-9]{2}[\"']?[[:space:]]*(#.*)?\$"
ANUBIS_DENY_2XX_ANY_RE="^[[:space:]]*DENY:[[:space:]]*[\"']?2[0-9]{2}([^0-9]|\$)"
ANUBIS_DENY_SET_RE="^[[:space:]]*DENY:[[:space:]]*[\"']?[0-9]+"

anubis_policy_deny() {
  # nginx auth_request treats any 2xx as a pass, so the policy's status_codes
  # DENY must not be 2xx (upstream ships DENY: 200, the default when unset)
  if grep -qE "$ANUBIS_DENY_2XX_RE" "$ANUBIS_POLICY"; then
    # keep the indentation and any trailing comment
    sed -i -E "s/^([[:space:]]*)DENY:[[:space:]]*[\"']?2[0-9]{2}[\"']?([[:space:]]*(#.*)?)\$/\1DENY: 403\2/" "$ANUBIS_POLICY"
  elif ! grep -q '^status_codes:' "$ANUBIS_POLICY"; then
    printf '\nstatus_codes:\n  CHALLENGE: 200\n  DENY: 403\n' >> "$ANUBIS_POLICY"
  elif ! grep -qE "$ANUBIS_DENY_SET_RE" "$ANUBIS_POLICY" && grep -qE '^status_codes:[[:space:]]*(#.*)?$' "$ANUBIS_POLICY"; then
    # a status_codes block without a DENY line
    sed -i -E '/^status_codes:[[:space:]]*(#.*)?$/a\  DENY: 403' "$ANUBIS_POLICY"
  fi
  if ! grep -qE "$ANUBIS_DENY_SET_RE" "$ANUBIS_POLICY" || grep -qE "$ANUBIS_DENY_2XX_ANY_RE" "$ANUBIS_POLICY"; then
    cecho "Error: could not set status_codes DENY: 403 in ${ANUBIS_POLICY}, edit it by hand" $boldred
    return 1
  fi
  return 0
}

# error_page 401 also catches the 401 auth_basic sends to ask for a password, so
# without these lines a password protected page redirects to Anubis instead of
# showing its prompt. Same text as config/nginx/anubis.conf, so an unedited older
# copy ends up identical to the shipped file
ANUBIS_PROMPT_FIX='  # a 401 from auth_basic keeps its password prompt\n  recursive_error_pages off;\n  if ($sent_http_www_authenticate) { return 401; }'
ANUBIS_REDIRECT_RE='^[[:space:]]*location[[:space:]][[:space:]]*@redirectToAnubis[[:space:]]*{[[:space:]]*$'

anubis_redirect_block() {
  # active lines of the @redirectToAnubis location in the live anubis.conf,
  # also when a hand edit changed its layout
  sed -n "/^[[:space:]]*location[[:space:]]*@redirectToAnubis/,/^[[:space:]]*}[[:space:]]*\$/p" "$ANUBIS_NGXCONF" | grep -v '^[[:space:]]*#'
}

anubis_prompt_fixed() {
  anubis_redirect_block | grep -qE '^[[:space:]]*if[[:space:]]*\([[:space:]]*\$sent_http_www_authenticate[[:space:]]*\)'
}

anubis_prompt_fix() {
  # add the fix to an existing anubis.conf and keep every other line
  [ -f "$ANUBIS_NGXCONF" ] || return 0
  anubis_prompt_fixed && return 0
  # only where the lines can go in without a duplicate directive
  if [[ "$(grep -c "$ANUBIS_REDIRECT_RE" "$ANUBIS_NGXCONF")" = '1' ]] && ! anubis_redirect_block | grep -q 'recursive_error_pages'; then
    \cp -pf "$ANUBIS_NGXCONF" "${ANUBIS_NGXCONF}.bak-${DT}" && sed -i "/${ANUBIS_REDIRECT_RE}/a\\${ANUBIS_PROMPT_FIX}" "$ANUBIS_NGXCONF"
  fi
  if anubis_prompt_fixed; then
    cecho "${ANUBIS_NGXCONF}: added the password prompt fix for auth_basic pages (previous file ${ANUBIS_NGXCONF}.bak-${DT})" $boldgreen
    cecho "if a vhost already uses it, apply the fix with: nginx -t && nprestart" $boldyellow
  else
    cecho "${ANUBIS_NGXCONF}: could not add the password prompt fix for auth_basic pages, add these lines" $boldyellow
    cecho "at the top of its location @redirectToAnubis block, then: nginx -t && nprestart" $boldyellow
    echo -e "$ANUBIS_PROMPT_FIX"
  fi
  return 0
}

# an older anubis.conf passes the page address to Anubis unencoded and without its
# port, so after the challenge a visitor loses every URL parameter after the first &
# and a non-standard port. It also sends Anubis no site name on HTTP/3. Same text as
# config/nginx/anubis.conf, like the prompt fix above
ANUBIS_HOST_RE='^[[:space:]]*proxy_set_header Host \$http_host;[[:space:]]*$'
ANUBIS_HOST_FIX='  # $http_host keeps a non-standard port, but is empty on HTTP/3. set_if_empty and\n  # set_escape_uri below need the set-misc module, which Centmin Mod builds by default\n  set $anubis_host $http_host;\n  set_if_empty $anubis_host $host;\n  proxy_set_header Host $anubis_host;'
ANUBIS_ADDRESS_RE='^[[:space:]]*return 307 /\.within\.website/?redir=\$scheme://\$host\$request_uri;[[:space:]]*$'
ANUBIS_ADDRESS_FIX='  # encode the address, or Anubis drops everything after its first &\n  set $anubis_host $http_host;\n  set_if_empty $anubis_host $host;\n  set_escape_uri $anubis_redir $scheme://$anubis_host$request_uri;\n  return 307 /.within.website/?redir=$anubis_redir;'

anubis_address_fixed() {
  ! anubis_redirect_block | grep -qE 'redir=[^;]*\$request_uri'
}

anubis_setmisc() {
  # 0 when the running nginx binary has set_if_empty and set_escape_uri
  nginx -V 2>&1 | grep -q 'set-misc'
}

anubis_address_fix() {
  # replace the redirect line of an existing anubis.conf and keep every other edit
  [ -f "$ANUBIS_NGXCONF" ] || return 0
  anubis_address_fixed && return 0
  if ! anubis_setmisc; then
    # nginx would refuse the new lines
    cecho "${ANUBIS_NGXCONF}: visitors lose URL parameters after the challenge. The fix needs the nginx" $boldyellow
    cecho "set-misc module: rebuild nginx as shown below, then run $0 install again" $boldyellow
    return 0
  fi
  if [[ "$(grep -c "$ANUBIS_ADDRESS_RE" "$ANUBIS_NGXCONF")" = '1' ]]; then
    # the prompt fix may already have saved the previous file
    if [ -f "${ANUBIS_NGXCONF}.bak-${DT}" ] || \cp -pf "$ANUBIS_NGXCONF" "${ANUBIS_NGXCONF}.bak-${DT}"; then
      sed -i "\\|${ANUBIS_ADDRESS_RE}|c\\${ANUBIS_ADDRESS_FIX}" "$ANUBIS_NGXCONF"
      if [[ "$(grep -c "$ANUBIS_HOST_RE" "$ANUBIS_NGXCONF")" = '1' ]]; then
        sed -i "\\|${ANUBIS_HOST_RE}|c\\${ANUBIS_HOST_FIX}" "$ANUBIS_NGXCONF"
      fi
    fi
  fi
  if anubis_address_fixed; then
    cecho "${ANUBIS_NGXCONF}: visitors now keep URL parameters and the port after the challenge (previous file ${ANUBIS_NGXCONF}.bak-${DT})" $boldgreen
    cecho "if a vhost already uses it, apply the fix with: nginx -t && nprestart" $boldyellow
  else
    cecho "${ANUBIS_NGXCONF}: visitors lose URL parameters after the challenge. In its location @redirectToAnubis" $boldyellow
    cecho "block, replace the 'return 307' line with these lines, then: nginx -t && nprestart" $boldyellow
    echo -e "$ANUBIS_ADDRESS_FIX"
  fi
  return 0
}

anubis_nginx_check() {
  # 0 when the running nginx binary has the modules anubis.conf and
  # anubis_check.conf need
  local missing='' var
  if nginx -V 2>&1 | grep -q -- '--with-http_auth_request_module'; then
    cecho "nginx has the auth_request module" $boldgreen
  else
    cecho "nginx was built without the auth_request module, which Anubis subrequest mode needs" $boldyellow
    missing='NGINX_AUTHREQ'
  fi
  if anubis_setmisc; then
    cecho "nginx has the set-misc module" $boldgreen
  else
    cecho "nginx was built without the set-misc module, which anubis.conf needs" $boldyellow
    missing="$missing ORESTY_SETMISC"
  fi
  [ -z "$missing" ] && return 0
  cecho "rebuild nginx:" $boldyellow
  for var in $missing; do
    if grep -qs "^${var}=" "${CONFIGSCANBASE}/custom_config.inc"; then
      echo "  - set ${var}='y' in ${CONFIGSCANBASE}/custom_config.inc (now: $(grep "^${var}=" "${CONFIGSCANBASE}/custom_config.inc" | tail -1))"
    else
      echo "  - echo \"${var}='y'\" >> ${CONFIGSCANBASE}/custom_config.inc"
    fi
  done
  echo "  - centmin.sh menu option 4 (Nginx Upgrade / Downgrade), the same nginx version rebuilds it"
  echo "  - nginx -V 2>&1 | grep -oE 'with-http_auth_request_module|set-misc'"
  return 1
}

anubis_vhost_includes() {
  # vhost and nginx config files with an active include of anubis*.conf, plus
  # files the running config loads with the Anubis auth_request check: nginx -T
  # also catches wildcard includes and renamed copies of the templates
  {
    grep -rlE --include='*.conf' '^[[:space:]]*include[[:space:]]+[^;#]*anubis(_check)?\.conf' /usr/local/nginx/conf 2>/dev/null
    if command -v nginx >/dev/null 2>&1; then
      nginx -T 2>/dev/null | awk '/^# configuration file .*:$/ { f = substr($0, 22); sub(/:$/, "", f) }
        /^[[:space:]]*auth_request[[:space:]]+\/\.within\.website\/x\/cmd\/anubis\/api\/check;/ { print f }'
    fi
  } | sort -u
}

anubis_install() {
  anubis_precheck || return 1
  echo
  # before the RPM steps, so a failed download can't skip them
  anubis_prompt_fix
  anubis_address_fix
  cecho "Install Anubis ${ANUBIS_VER} (${ANUBIS_RPM})" $boldyellow
  mkdir -p "${DIR_TMP}/anubis"
  local rpmfile="${DIR_TMP}/anubis/${ANUBIS_RPM}"
  if anubis_rpm_ok "$rpmfile"; then
    cecho "${ANUBIS_RPM} found, skipping download..." $boldgreen
  else
    rm -f "$rpmfile"
    echo "wget --progress=bar ${ANUBIS_RPM_URL} -O ${rpmfile} --tries=3"
    wget --progress=bar "$ANUBIS_RPM_URL" -O "$rpmfile" --tries=3
    if ! anubis_rpm_ok "$rpmfile"; then
      cecho "Error: ${ANUBIS_RPM} download failed, invalid RPM or sha256 mismatch" $boldred
      rm -f "$rpmfile"
      return 1
    fi
  fi
  if [ -z "$ANUBIS_RPM_SHA256" ]; then
    cecho "no known sha256 for ANUBIS_VER='${ANUBIS_VER}' (default ${ANUBIS_VER_DEFAULT}), RPM sha256 not checked" $boldyellow
  fi
  # installs, or upgrades an older installed version
  dnf -y install "$rpmfile" || return 1
  if [[ ! -x /usr/bin/anubis || ! -f /etc/anubis/default.env || ! -f /usr/share/doc/anubis/botPolicies.yaml ]]; then
    cecho "Error: anubis RPM files missing (/usr/bin/anubis, /etc/anubis/default.env or /usr/share/doc/anubis/botPolicies.yaml)" $boldred
    return 1
  fi

  # the port Anubis listens on, which anubis.conf must use too
  local port="$ANUBIS_PORT" env_port
  if [ ! -f "$ANUBIS_ENV" ]; then
    \cp -f /etc/anubis/default.env "$ANUBIS_ENV"
    chmod 0600 "$ANUBIS_ENV"
    # upstream default.env has no trailing newline, appended keys need one
    sed -i -e '$a\' "$ANUBIS_ENV"
    # loopback only, upstream binds every interface
    anubis_env_set BIND "127.0.0.1:${ANUBIS_PORT}"
    anubis_env_set METRICS_BIND "127.0.0.1:${ANUBIS_METRICS_PORT}"
    # a single space: subrequest mode, nginx serves the site itself
    anubis_env_set TARGET '" "'
    anubis_env_set POLICY_FNAME "$ANUBIS_POLICY"
    # persistent signing key, so passed challenges survive restarts and upgrades
    anubis_env_set ED25519_PRIVATE_KEY_HEX "$(openssl rand -hex 32)"
    cecho "created ${ANUBIS_ENV}" $boldgreen
  else
    cecho "${ANUBIS_ENV} exists, left unchanged" $boldgreen
    # the running Anubis keeps the existing BIND port, so a later ANUBIS_PORT
    # change must not move anubis.conf away from it
    env_port=$(anubis_bind_port)
    if [[ "$env_port" =~ ^[0-9]+$ && "$env_port" != "$ANUBIS_PORT" ]]; then
      cecho "ANUBIS_PORT='${ANUBIS_PORT}' differs from BIND port ${env_port} in ${ANUBIS_ENV}, keeping ${env_port}" $boldyellow
      cecho "  to change the port, edit BIND there and the port in /usr/local/nginx/conf/anubis.conf, then restart ${ANUBIS_SERVICE} and reload nginx" $boldyellow
      port="$env_port"
    fi
  fi

  if [ ! -f "$ANUBIS_POLICY" ]; then
    \cp -f /usr/share/doc/anubis/botPolicies.yaml "$ANUBIS_POLICY"
    chmod 0644 "$ANUBIS_POLICY"
    anubis_policy_deny || return 1
    cecho "created ${ANUBIS_POLICY} (status_codes DENY: 403)" $boldgreen
  elif grep -qE "$ANUBIS_DENY_2XX_ANY_RE" "$ANUBIS_POLICY" || ! grep -qE "$ANUBIS_DENY_SET_RE" "$ANUBIS_POLICY"; then
    # an existing policy with a 2xx or no DENY lets denied requests through nginx
    \cp -pf "$ANUBIS_POLICY" "${ANUBIS_POLICY}.bak-${DT}"
    anubis_policy_deny || return 1
    cecho "${ANUBIS_POLICY} had a 2xx or no status_codes DENY, set DENY: 403 (previous file ${ANUBIS_POLICY}.bak-${DT})" $boldyellow
  else
    cecho "${ANUBIS_POLICY} exists, left unchanged" $boldgreen
  fi

  local ngxconf
  for ngxconf in anubis.conf anubis_check.conf; do
    # centmin.sh initial installs copy config/nginx, so an anubis.conf identical
    # to the shipped one still gets a non-default port
    if [[ -d /usr/local/nginx/conf ]] && { [[ ! -f "/usr/local/nginx/conf/${ngxconf}" ]] || { [[ "$ngxconf" = 'anubis.conf' && "$port" != '8923' ]] && cmp -s "${CM_INSTALLDIR}/config/nginx/${ngxconf}" "/usr/local/nginx/conf/${ngxconf}"; }; }; then
      if [ -f "${CM_INSTALLDIR}/config/nginx/${ngxconf}" ]; then
        \cp -f "${CM_INSTALLDIR}/config/nginx/${ngxconf}" "/usr/local/nginx/conf/${ngxconf}"
        if [[ "$ngxconf" = 'anubis.conf' && "$port" != '8923' ]]; then
          sed -i "s|127.0.0.1:8923|127.0.0.1:${port}|g" "/usr/local/nginx/conf/${ngxconf}"
        fi
        cecho "created /usr/local/nginx/conf/${ngxconf}" $boldgreen
      else
        cecho "${CM_INSTALLDIR}/config/nginx/${ngxconf} not found, run cmupdate" $boldyellow
      fi
    fi
  done

  systemctl daemon-reload
  systemctl enable "$ANUBIS_SERVICE"
  # restart picks up an upgraded binary
  systemctl restart "$ANUBIS_SERVICE"
  sleep 2
  if ! systemctl is-active --quiet "$ANUBIS_SERVICE"; then
    cecho "Error: ${ANUBIS_SERVICE} did not start" $boldred
    journalctl -u "$ANUBIS_SERVICE" --no-pager -n 20
    return 1
  fi
  cecho "${ANUBIS_SERVICE} running on 127.0.0.1:${port}" $boldgreen
  echo
  anubis_nginx_check
  echo
  cecho "Protect a vhost: in its server {} block add" $boldyellow
  echo "  include /usr/local/nginx/conf/anubis.conf;"
  echo "  include /usr/local/nginx/conf/anubis_check.conf;"
  echo "then: nginx -t && nprestart"
  if [ -f "${ANUBIS_NGXCONF}.bak-${DT}" ] && ! cmp -s "${ANUBIS_NGXCONF}.bak-${DT}" "$ANUBIS_NGXCONF"; then
    cecho "${ANUBIS_NGXCONF} was changed: if a vhost already uses it, run nginx -t && nprestart" $boldyellow
  fi
  echo "HTTPS vhosts only unless COOKIE_SECURE=false and COOKIE_PARTITIONED=false are set in ${ANUBIS_ENV}, see /usr/local/nginx/conf/anubis.conf"
  return 0
}

anubis_status() {
  echo
  if rpm -q anubis >/dev/null 2>&1; then
    cecho "package: $(rpm -q anubis)" $boldgreen
  else
    cecho "package: anubis not installed" $boldyellow
  fi
  if systemctl is-active --quiet "$ANUBIS_SERVICE"; then
    cecho "service: ${ANUBIS_SERVICE} active" $boldgreen
  else
    cecho "service: ${ANUBIS_SERVICE} not active" $boldyellow
  fi
  systemctl status "$ANUBIS_SERVICE" --no-pager -l 2>/dev/null | head -n 12
  echo
  if [ -f "$ANUBIS_ENV" ]; then
    echo "${ANUBIS_ENV}:"
    grep -E '^(BIND|METRICS_BIND|TARGET|POLICY_FNAME|DIFFICULTY|COOKIE_SECURE)=' "$ANUBIS_ENV" | sed -e 's|^|  |'
  fi
  if [ -f "$ANUBIS_POLICY" ]; then
    echo "${ANUBIS_POLICY} status_codes:"
    grep -A2 '^status_codes:' "$ANUBIS_POLICY" | sed -e 's|^|  |'
  fi
  local check_port check_url check_code
  check_port=$(anubis_bind_port)
  check_url="http://127.0.0.1:${check_port:-$ANUBIS_PORT}/.within.website/x/cmd/anubis/api/check"
  check_code=$(curl -s --noproxy '*' -m 5 -o /dev/null -w '%{http_code}' -H 'X-Real-IP: 127.0.0.1' "$check_url")
  echo "check endpoint ${check_url} (curl, no cookie): HTTP ${check_code}"
  # the default policy lets curl in, so ask again as a visitor's browser would. The
  # address is a documentation one, a policy may allow 127.0.0.1
  check_code=$(curl -s --noproxy '*' -m 5 -o /dev/null -w '%{http_code}' -H 'X-Real-IP: 203.0.113.1' -H 'X-Original-URI: /' -A 'Mozilla/5.0 (X11; Linux x86_64; rv:140.0) Gecko/20100101 Firefox/140.0' "$check_url")
  case "$check_code" in
    401 ) cecho "browser check: challenged (HTTP 401)" $boldgreen ;;
    200 ) cecho "browser check: not challenged (HTTP 200), a rule in ${ANUBIS_POLICY} lets browsers in" $boldyellow ;;
    403 ) cecho "browser check: denied (HTTP 403), a rule in ${ANUBIS_POLICY} blocks browsers" $boldyellow ;;
    000 ) cecho "browser check: no answer from Anubis" $boldyellow ;;
    * ) cecho "browser check: HTTP ${check_code}, expected 401 (challenged)" $boldyellow ;;
  esac
  echo
  anubis_nginx_check
  echo
  local vhosts
  vhosts=$(anubis_vhost_includes)
  if [ -n "$vhosts" ]; then
    echo "nginx config files including anubis*.conf:"
    echo "$vhosts" | sed -e 's|^|  |'
  else
    echo "no nginx config file includes anubis*.conf"
  fi
  if [ -f "$ANUBIS_NGXCONF" ] && ! anubis_prompt_fixed; then
    echo
    cecho "${ANUBIS_NGXCONF} lacks the password prompt fix: auth_basic pages behind Anubis" $boldyellow
    cecho "redirect instead of asking for the password. To add it: $0 install" $boldyellow
  fi
  if [ -f "$ANUBIS_NGXCONF" ] && ! anubis_address_fixed; then
    echo
    cecho "${ANUBIS_NGXCONF} lacks the page address fix: visitors lose URL parameters after the" $boldyellow
    cecho "first & when they pass the challenge. To add it: $0 install" $boldyellow
  fi
  return 0
}

anubis_uninstall() {
  anubis_precheck || return 1
  local vhosts
  vhosts=$(anubis_vhost_includes)
  if [ -n "$vhosts" ]; then
    cecho "These nginx config files still include anubis*.conf, and every protected request" $boldred
    cecho "would fail with 500 once Anubis stops. Remove those include lines first:" $boldred
    echo "$vhosts" | sed -e 's|^|  |'
    echo "then: nginx -t && nprestart, and run $0 uninstall again"
    return 1
  fi
  systemctl disable --now "$ANUBIS_SERVICE" 2>/dev/null
  if rpm -q anubis >/dev/null 2>&1; then
    dnf -y remove anubis || return 1
  fi
  systemctl daemon-reload
  cecho "Anubis removed. Kept for a later reinstall, delete them by hand if not needed:" $boldgreen
  echo "  ${ANUBIS_ENV} (holds the signing key)"
  echo "  ${ANUBIS_POLICY}"
  echo "  /usr/local/nginx/conf/anubis.conf /usr/local/nginx/conf/anubis_check.conf"
  return 0
}

######################################################
case "$1" in
  install )
    anubis_install 2>&1 | tee "${CENTMINLOGDIR}/centminmod_anubis_install_${DT}.log"
    exit "${PIPESTATUS[0]}"
    ;;
  status )
    anubis_status
    ;;
  uninstall )
    anubis_uninstall 2>&1 | tee "${CENTMINLOGDIR}/centminmod_anubis_uninstall_${DT}.log"
    exit "${PIPESTATUS[0]}"
    ;;
  * )
    echo
    echo "Usage:"
    echo
    echo "$0 {install|status|uninstall}"
    echo
    ;;
esac

exit
