#!/bin/bash
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
#################################################################
# acme.sh --pre-hook script
#################################################################
DT=$(date +"%d%m%y-%H%M%S")
SCRIPTDIR="$(cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd)"
BASEDIR=$(dirname $SCRIPTDIR)

# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"

shopt -s expand_aliases
for g in "" e f; do
    alias ${g}grep="LC_ALL=C ${g}grep"  # speed-up grep, egrep, fgrep
done

nginx_server_root() {
  # nginx_server_root FILE DOMAIN: print the server level root of the server block in
  # FILE that has DOMAIN in server_name, its TLS block when there is one. Prints
  # nothing when that block has no root of its own or when blocks disagree
  LC_ALL=C awk -v site="$2" '
  function directive() {
    if (b && depth == 1) {
      if (cmd == "server_name") names[b] = names[b] args " "
      if (cmd == "root") root[b] = substr(args, 2)
      if ((cmd == "listen" && args ~ / (ssl|quic)( |$)/) || (cmd == "ssl" && args == " on")) tls[b] = 1
    }
    cmd = args = ""
  }
  {
    s = $0
    sub(/\r$/, "", s)
    # drop escapes, ${variables}, comments and what quotes hide from nginx
    gsub(/\\./, "_", s)
    gsub(/\$\{[^}]*\}/, "$_", s)
    while (match(s, /"[^"]*"|\047[^\047]*\047/)) {
      q = substr(s, RSTART + 1, RLENGTH - 2)
      if (lua) q = "_"
      gsub(/[][{}()#;"\047 \t]/, "_", q)
      s = substr(s, 1, RSTART - 1) q substr(s, RSTART + RLENGTH)
    }
    if (lua) sub(/--.*/, "", s)
    else if (match(s, /(^|[ \t;{}])#/)) s = substr(s, 1, RSTART + RLENGTH - 2)
    gsub(/[{};]/, " & ", s)
    n = split(s, word, /[ \t]+/)
    for (i = 1; i <= n; i++) {
      w = word[i]
      if (w == "") continue
      if (lua) {
        if (w == "{") lua++
        if (w == "}" && !--lua) cmd = args = ""
      } else if (w == "{") {
        if (cmd ~ /_by_lua_block$/) { lua = 1; continue }
        if (!depth++ && cmd == "server") b = ++blocks
        cmd = args = ""
      } else if (w == "}") {
        if (!--depth) b = 0
        cmd = args = ""
      } else if (w == ";") directive()
      else if (cmd == "") cmd = w
      else args = args " " w
    }
  }
  END {
    if (depth || lua) exit
    for (i = 1; i <= blocks; i++) if (index(tolower(names[i]), " " tolower(site) " ")) {
      if (tls[i] && !istls) { istls = 1; count = 0 }
      if (istls && !tls[i]) continue
      if (count++ && root[i] != found) exit
      found = root[i]
    }
    print found
  }' "$1"
}

webroot_order_update() {
  # webroot_order_update FILE ROOT: set the web root in acme.sh order FILE to ROOT.
  # An order in DNS mode or with more than one web root is left alone. Returns 1 if the
  # save fails
  local order_conf=$1 order_root=$2 order_webroot order_part order_old='' order_backup order_new=''
  [[ -f "$order_conf" ]] || return 0
  order_webroot=$(grep '^Le_Webroot=' "$order_conf" | tail -n1 | cut -d'=' -f2- | tr -d "'")
  echo "Le_Webroot: $order_webroot in $order_conf"
  while read -r order_part; do
    [[ "$order_part" = /* ]] || continue
    if [[ "$order_old" && "$order_part" != "$order_old" ]]; then
      echo "The order has more than one web root. It is unchanged."
      return 0
    fi
    order_old=$order_part
  done < <(echo "$order_webroot" | tr ',' '\n')
  if [[ -z "$order_old" || "${order_old%/}" = "${order_root%/}" ]]; then
    echo "The root paths match or the order has no web root. Proceeding with the acme.sh operation."
    return 0
  fi
  echo "Error: The root paths in the acme.sh and nginx configurations do not match. Updating the acme.sh configuration..."
  order_webroot=${order_webroot//"$order_old"/$order_root}
  if [[ "$CHECK_MODE" = 'liverun' ]]; then
    # Make a backup of the original acme.sh configuration, then replace it in one step
    order_backup="${order_conf}-${DT}.bak"
    if ! cp "$order_conf" "$order_backup" || ! order_new=$(mktemp "${order_conf}.XXXXXX") ||
      ! cp -p "$order_conf" "$order_new" ||
      ! sed "s|^Le_Webroot=.*|Le_Webroot='$order_webroot'|" "$order_conf" > "$order_new" ||
      ! mv -f "$order_new" "$order_conf"; then
      rm -f "$order_backup" ${order_new:+"$order_new"}
      echo "Cannot change $order_conf, so its saved web root is still $order_old. Check the disk space and permissions, then renew again." >&2
      return 1
    fi
  else
    echo "cp $order_conf ${order_conf}-${DT}.bak"
    echo "sed -i \"s|^Le_Webroot=.*|Le_Webroot='$order_webroot'|\" \"$order_conf\""
  fi
}

webroot_checks() {
  CHECK_MODE=$1
  WEBROOT_DOMAIN=$2
  # Acme.sh configuration file
  ACME_CONF_FILE="/root/.acme.sh/${WEBROOT_DOMAIN}/${WEBROOT_DOMAIN}.conf"
  ACME_CONF_FILE_ECC="/root/.acme.sh/${WEBROOT_DOMAIN}_ecc/${WEBROOT_DOMAIN}.conf"
  # an ECDSA only cert has no RSA conf: check its ECC conf instead, else this
  # hook fails and acme.sh aborts the ECDSA cert issue or renewal
  if [[ ! -f "$ACME_CONF_FILE" && -f "$ACME_CONF_FILE_ECC" ]]; then
    ACME_CONF_FILE="$ACME_CONF_FILE_ECC"
    ACME_CONF_FILE_ECC=""
  fi

  # Nginx configuration file
  NGINX_CONF_FILE="/usr/local/nginx/conf/conf.d/${WEBROOT_DOMAIN}.ssl.conf"

  # Check if the acme.sh configuration file exists
  if [[ -f "$ACME_CONF_FILE" && -f "$NGINX_CONF_FILE" ]]; then
    # Get the root path from the nginx configuration
    NGINX_ROOT_PATH=$(nginx_server_root "$NGINX_CONF_FILE" "$WEBROOT_DOMAIN")
    echo "Nginx root path: $NGINX_ROOT_PATH"
    # a relative path, a path with a variable or a missing directory can not serve
    # the challenge file: leave the order as it was issued
    if [[ "$NGINX_ROOT_PATH" != /* || "$NGINX_ROOT_PATH" = *[!A-Za-z0-9._/~+@=-]* || ! -d "$NGINX_ROOT_PATH" ]]; then
      echo "No existing absolute root directory for $WEBROOT_DOMAIN in $NGINX_CONF_FILE. The acme.sh configuration is unchanged."
      return 0
    fi
    webroot_order_update "$ACME_CONF_FILE" "$NGINX_ROOT_PATH" || return 1
    webroot_order_update "$ACME_CONF_FILE_ECC" "$NGINX_ROOT_PATH" || return 1
    return 0
  else
    echo "The acme.sh configuration file ${ACME_CONF_FILE} does not exist or"
    echo "The Nginx HTTPS vhost configuration file ${NGINX_CONF_FILE} does not exist"
    return 1
  fi
}

case "$1" in
    all-check )
        webroot_checks liverun "$2"
        ;;
    all-check-dryrun )
        webroot_checks dryrun "$2"
        ;;
    webroot-check )
        webroot_checks liverun "$2"
        ;;
    webroot-check-dryrun )
        webroot_checks dryrun "$2"
        ;;
    * )
    echo "$0 all-check domain.com"
    echo "$0 all-check-dryrun domain.com"
    echo "$0 webroot-check domain.com"
    echo "$0 webroot-check-dryrun domain.com"
        ;;
esac