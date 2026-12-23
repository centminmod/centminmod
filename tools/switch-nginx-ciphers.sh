#!/bin/bash
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
################################################################
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"
################################################################
# intermediate ssl ciphers
# nginx
# https://ssl-config.mozilla.org/#server=nginx&version=1.20.0&config=intermediate&openssl=1.1.1&guideline=5.6
# https://ssl-config.mozilla.org/#server=nginx&version=1.9.10&config=intermediate&openssl=1.1.1k&guideline=5.6
# postfix
# https://ssl-config.mozilla.org/#server=postfix&version=2.10&config=intermediate&openssl=1.0.2i&guideline=5.6
################################################################
DT=$(date +"%d%m%y-%H%M%S")
DIR_TMP='/svr-setup'
CENTMINLOGDIR='/root/centminlogs'
################################################################
# 2048 or 3072bit FFDHE param file
dhparam='3072'
# originals of the changed vhosts and dhparam files
ciphers_backupdir="${CENTMINLOGDIR}/switch-nginx-ciphers-${DT}"
################################################################

if [ ! -d "$CENTMINLOGDIR" ]; then
  mkdir -p "$CENTMINLOGDIR"
fi

testssl_run() {
  vhostname="$1"
  mkdir -p /opt
  cd /opt
  rm -rf /opt/testssl
  git clone --depth 1 https://github.com/drwetter/testssl.sh.git testssl >/dev/null 2>&1
  if [[ ! "$(grep 'testssl.sh=' $HOME/.bashrc)" ]]; then
    echo "alias testssl.sh='/opt/testssl/testssl.sh'" >> "$HOME/.bashrc"
  fi
  echo "testssl.sh --nodns=min --wide -p -c -f -E -S -P --quiet https://${vhostname}"
  /opt/testssl/testssl.sh --nodns=min --wide -p -c -f -E -S -P --quiet "https://${vhostname}" | tee "${CENTMINLOGDIR}/testssl-${vhostname}-${DT}.log"
}

ciphers_precheck() {
  if ! nginx -t; then
    echo "nginx -t fails before any change, nothing was changed. Fix the error above first"
    exit 1
  fi
}

ciphers_put() {
  # ciphers_put FILE SOURCE [COMMAND]: replace FILE in one step with a copy of SOURCE, or with the
  # output of COMMAND and the owner and mode of SOURCE. After a failed write FILE is unchanged
  local target new
  target=$(readlink -f "$1") && new=$(mktemp "${target}.XXXXXX") || return 1
  if \cp -afL "$2" "$new" && { [[ -z "$3" ]] || { "$3" > "$new" && [[ -s "$new" ]]; }; } &&
    \mv -f "$new" "$target"; then
    return 0
  fi
  \rm -f "$new"
  return 1
}

ciphers_backup() {
  # copy a file to $ciphers_backupdir before its first change, under its real path. Only a
  # complete copy may stay there
  local file
  file=$(readlink -f "$1")
  [[ -f "$file" && "$file" != "$ciphers_newfile" && ! -f "${ciphers_backupdir}$file" ]] || return 0
  if ! mkdir -p "$ciphers_backupdir" || ! cp -aL --parents "$file" "$ciphers_backupdir" ||
    ! cmp -s "$file" "${ciphers_backupdir}$file"; then
    \rm -f "${ciphers_backupdir}$file"
    echo "failed: could not back up $1"
    ciphers_error=1
    return 1
  fi
}

ciphers_finish() {
  # reload when every change was written and nginx -t passes, else restore the originals
  if [[ -z "$ciphers_error" ]] && nginx -t; then
    if [ -d "$ciphers_backupdir" ]; then
      echo "previous files are in $ciphers_backupdir"
    fi
    service nginx reload
    return
  fi
  echo "failed: restoring the previous files from $ciphers_backupdir, nginx was not reloaded"
  if [[ "$ciphers_newfile" ]]; then
    \rm -f "$ciphers_newfile" || echo "failed: remove $ciphers_newfile by hand"
  fi
  while read -r f; do
    cmp -s "${ciphers_backupdir}$f" "$f" || ciphers_put "$f" "${ciphers_backupdir}$f" ||
      echo "failed: $f keeps the new settings. Restore it by hand from ${ciphers_backupdir}$f"
  done < <(find "$ciphers_backupdir" -type f 2>/dev/null | sed "s|^${ciphers_backupdir}||")
  nginx -t
  exit 1
}

dhparam_text() {
if [[ "$dhparam" = '3072' ]]; then
  echo '-----BEGIN DH PARAMETERS-----
MIIBiAKCAYEA//////////+t+FRYortKmq/cViAnPTzx2LnFg84tNpWp4TZBFGQz
+8yTnc4kmz75fS/jY2MMddj2gbICrsRhetPfHtXV/WVhJDP1H18GbtCFY2VVPe0a
87VXE15/V8k1mE8McODmi3fipona8+/och3xWKE2rec1MKzKT0g6eXq8CrGCsyT7
YdEIqUuyyOP7uWrat2DX9GgdT0Kj3jlN9K5W7edjcrsZCwenyO4KbXCeAvzhzffi
7MA0BM0oNC9hkXL+nOmFg/+OTxIy7vKBg8P+OxtMb61zO7X8vC7CIAXFjvGDfRaD
ssbzSibBsu/6iGtCOGEfz9zeNVs7ZRkDW7w09N75nAI4YbRvydbmyQd62R0mkff3
7lmMsPrBhtkcrv4TCYUTknC0EwyTvEN5RPT9RFLi103TZPLiHnH1S/9croKrnJ32
nuhtK8UiNjoNq8Uhl5sN6todv5pC1cRITgq80Gv6U93vPBsg7j/VnXwl5B0rZsYu
N///////////AgEC
-----END DH PARAMETERS-----'
elif [[ "$dhparam" = '2048' ]]; then
  echo '-----BEGIN DH PARAMETERS-----
MIIBCAKCAQEA//////////+t+FRYortKmq/cViAnPTzx2LnFg84tNpWp4TZBFGQz
+8yTnc4kmz75fS/jY2MMddj2gbICrsRhetPfHtXV/WVhJDP1H18GbtCFY2VVPe0a
87VXE15/V8k1mE8McODmi3fipona8+/och3xWKE2rec1MKzKT0g6eXq8CrGCsyT7
YdEIqUuyyOP7uWrat2DX9GgdT0Kj3jlN9K5W7edjcrsZCwenyO4KbXCeAvzhzffi
7MA0BM0oNC9hkXL+nOmFg/+OTxIy7vKBg8P+OxtMb61zO7X8vC7CIAXFjvGDfRaD
ssbzSibBsu/6iGtCOGEoXJf//////////wIBAg==
-----END DH PARAMETERS-----'
fi
}

dhparam_setup() {
  vhostconfig_dhparam="$1"
  vhost_name=$(cat "$vhostconfig_dhparam" | grep '^\([^#]*\)server_name' | awk '{print $2}' | head -n1)
  if [ -f "/usr/local/nginx/conf/ssl/${vhost_name}/${vhost_name}.crt.key.conf" ]; then
    letsencrypt_dhparam_file="/usr/local/nginx/conf/ssl/${vhost_name}/${vhost_name}.crt.key.conf"
    dhparam_dir="$(dirname "$letsencrypt_dhparam_file")"
  else
    letsencrypt_dhparam_file=
    dhparam_dir=
  fi
  if [[ ! -e /usr/local/nginx/conf/ssl/dhparam.pem ]] && : > /usr/local/nginx/conf/ssl/dhparam.pem; then
    # there is no original to restore: ciphers_finish removes this file instead
    ciphers_newfile=$(readlink -f /usr/local/nginx/conf/ssl/dhparam.pem)
  fi
  ciphers_backup /usr/local/nginx/conf/ssl/dhparam.pem || return
  # a bulk run gets here once per vhost: keep the 1st copy
  if [[ -f /usr/local/nginx/conf/ssl/dhparam.pem && -z "$ciphers_newfile" && ! -f "/usr/local/nginx/conf/ssl/dhparam.pem-backup-${DT}" ]] &&
    ! ciphers_put "/usr/local/nginx/conf/ssl/dhparam.pem-backup-${DT}" /usr/local/nginx/conf/ssl/dhparam.pem; then
    echo "failed: could not back up /usr/local/nginx/conf/ssl/dhparam.pem"
    ciphers_error=1
    return 1
  fi
  echo "setup ffdhe${dhparam} dhparam file: /usr/local/nginx/conf/ssl/dhparam.pem"
  if ! ciphers_put /usr/local/nginx/conf/ssl/dhparam.pem /usr/local/nginx/conf/ssl/dhparam.pem dhparam_text; then
    echo "failed: could not write /usr/local/nginx/conf/ssl/dhparam.pem"
    ciphers_error=1
    return 1
  fi
  if [ -f "$letsencrypt_dhparam_file" ]; then
    param_file=$(grep 'ssl_dhparam' "/usr/local/nginx/conf/ssl/${vhost_name}/${vhost_name}.crt.key.conf" | grep -v '#' | sed -e 's|;||g' | awk -F 'ssl_dhparam ' '{print $2}' | tr -d '[:space:]')
    param_msg="referenced in $letsencrypt_dhparam_file"
  else
    param_file=$(grep 'ssl_dhparam' "$vhostconfig_dhparam" | grep -v '#' | sed -e 's|;||g' | awk -F 'ssl_dhparam ' '{print $2}' | tr -d '[:space:]')
    dhparam_dir="$(dirname "$param_file")"
    param_msg=
  fi
  if [[ -f /usr/local/nginx/conf/ssl/dhparam.pem && -f "$param_file" ]]; then 
    echo "replace: $param_file $param_msg"
    if ciphers_backup "$param_file" && ! ciphers_put "$param_file" /usr/local/nginx/conf/ssl/dhparam.pem; then
      echo "failed: could not write $param_file"
      ciphers_error=1
    fi
  else
    echo "skip replacement for: ssl_dhparam file"
  fi
}

switch_ciphers_bulk() {
  choice="$1"
  reload="$2"
  ciphers_precheck
  while read -r f; do
    # after a failed write everything is restored, so change nothing more
    [[ -z "$ciphers_error" ]] || break
    echo -e "\n------------------------------------------\nswitch $f\n------------------------------------------";
    switch_ciphers "$f" "$choice" "$reload";
  done < <(find /usr/local/nginx/conf/conf.d/ -type f -name "*.ssl.conf")
  echo
  ciphers_finish
}

switch_ciphers() {
  vhostconfig="$1"
  choice="$2"
  reload="$3"
  if [ -f "$vhostconfig" ]; then
    # edit a symlinked vhost's file, sed -i would replace the symlink
    vhostconfig=$(readlink -f "$vhostconfig")
    if [[ "$reload" != 'quiet' ]]; then
      ciphers_precheck
    fi
    ciphers_backup "$vhostconfig" || return
    if [[ "$choice" = 'int' ]]; then
      source_ciphers=$(grep 'ssl_ciphers ' $vhostconfig | grep -v '#')
      ciphers='  ssl_ciphers ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:DHE-RSA-AES128-GCM-SHA256:DHE-RSA-AES256-GCM-SHA384;'
      echo
      echo "switched on: ssl_prefer_server_ciphers"
      sed -i "s|^\([^#]*\)ssl_prefer_server_ciphers .*|  ssl_prefer_server_ciphers   on;|g" "$vhostconfig" || ciphers_error=1
      echo -n "set: "
      grep 'ssl_prefer_server_ciphers' "$vhostconfig" | grep -v '#'
    elif [[ "$choice" = 'def' ]]; then
      source_ciphers=$(grep 'ssl_ciphers ' $vhostconfig | grep -v '#')
      ciphers='  ssl_ciphers ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:DHE-RSA-AES128-GCM-SHA256:DHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-AES128-SHA256:ECDHE-RSA-AES128-SHA256:ECDHE-ECDSA-AES128-SHA:ECDHE-RSA-AES256-SHA384:ECDHE-RSA-AES128-SHA:ECDHE-ECDSA-AES256-SHA384:ECDHE-ECDSA-AES256-SHA:ECDHE-RSA-AES256-SHA:DHE-RSA-AES128-SHA256:DHE-RSA-AES128-SHA:DHE-RSA-AES256-SHA256:DHE-RSA-AES256-SHA:ECDHE-ECDSA-DES-CBC3-SHA:ECDHE-RSA-DES-CBC3-SHA:EDH-RSA-DES-CBC3-SHA:AES128-GCM-SHA256:AES256-GCM-SHA384:AES128-SHA256:AES256-SHA256:AES128-SHA:AES256-SHA:DES-CBC3-SHA:!DSS;'
      echo
      echo "switched on: ssl_prefer_server_ciphers"
      sed -i "s|^\([^#]*\)ssl_prefer_server_ciphers .*|  ssl_prefer_server_ciphers   on;|g" "$vhostconfig" || ciphers_error=1
      echo -n "set: "
      grep 'ssl_prefer_server_ciphers' "$vhostconfig" | grep -v '#'
    fi
    sed -i "s|^\([^#]*\)ssl_ciphers .*|${ciphers}|g" "$vhostconfig" || ciphers_error=1
    dhparam_setup "$vhostconfig"
    echo
    echo "switched off ssl_session_tickets"
    sed -i "s|^\([^#]*\)ssl_session_tickets .*|  ssl_session_tickets off;|g" "$vhostconfig" || ciphers_error=1
    echo -n "set: "
    grep 'ssl_session_tickets' "$vhostconfig" | grep -v '#'
    echo
    echo "switched ssl_ciphers"
    echo -n "set: "
    grep 'ssl_ciphers' "$vhostconfig" | grep -v '#'
    if [[ "$reload" != 'quiet' ]]; then
      echo
      ciphers_finish
    fi
  else
    echo "nginx vhost file not found: $vhostconfig"
  fi
}

help() {
  echo
  echo "Usage:"
  echo
  echo "$0 intermediate-bulk"
  echo "$0 intermediate /usr/local/nginx/conf/conf.d/domain.com.ssl.conf"
  echo "$0 old-default-bulk"
  echo "$0 old-default /usr/local/nginx/conf/conf.d/domain.com.ssl.conf"
  echo "$0 testssl domain.com:443"
}

case "$1" in
  intermediate-bulk )
    switch_ciphers_bulk int quiet
    ;;
  intermediate )
    switch_ciphers "$2" int
    ;;
  old-default-bulk )
    switch_ciphers_bulk def quiet
    ;;
  old-default )
    switch_ciphers "$2" def
    ;;
  testssl )
    testssl_run "$2"
    ;;
  * )
    help
    ;;
esac