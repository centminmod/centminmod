#!/bin/bash
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
###################################################
# tool to update Cloudflare Authenticated Origin Pulls
# certificates
# https://community.centminmod.com/threads/13847/
###################################################
DT=$(date +"%d%m%y-%H%M%S")
cf_auth_origin_cert_dir='/usr/local/nginx/conf/ssl/cloudflare'
cf_auth_origin_cert='https://gist.githubusercontent.com/centminmod/020e3580eb03f1c36ced83b94fe4e1c5/raw/origin.crt'

cfauthorigin_cronsetup() {
  if [[ -z "$(crontab -l 2>&1 | grep '/usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh')" && -f "/usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh" ]]; then
    mkdir -p /etc/centminmod/cronjobs/
    crontab -l > /etc/centminmod/cronjobs/cronjoblist-before-cf-auth-origin-pull-update.txt
    sed -i '/cf-authenticated-origin-cert-update.sh/d' /etc/centminmod/cronjobs/cronjoblist-before-cf-auth-origin-pull-update.txt
    echo "0 0 * * 5 /usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh update >/dev/null 2>&1" >> /etc/centminmod/cronjobs/cronjoblist-before-cf-auth-origin-pull-update.txt
    crontab /etc/centminmod/cronjobs/cronjoblist-before-cf-auth-origin-pull-update.txt
  fi
}

cforigin_valid() {
  # true for a complete PEM file whose first certificate is an unexpired CA
  local certs
  certs=$(grep -c -- '-----BEGIN CERTIFICATE-----' "$1")
  [[ "$certs" -gt '0' && "$certs" -eq "$(grep -c -- '-----END CERTIFICATE-----' "$1")" ]] &&
  openssl crl2pkcs7 -nocrl -certfile "$1" -out /dev/null 2>/dev/null &&
  openssl x509 -in "$1" -noout -checkend 0 >/dev/null 2>&1 &&
  openssl x509 -in "$1" -noout -text 2>/dev/null | grep -q 'CA:TRUE'
}

cforigin_fetch() {
  # cforigin_fetch URL TARGET [wget options]
  # download next to the target and only then replace it, so a failed or
  # wrong download never touches a working origin.crt
  local url=$1 target=$2 newcrt
  shift 2
  newcrt=$(mktemp "${target%/*}/.origin.crt.XXXXXX") || return 1
  if wget "$@" -T 30 -t 3 -O "$newcrt" "$url" && cforigin_valid "$newcrt" && chmod 0644 "$newcrt" && mv -f "$newcrt" "$target"; then
    return 0
  fi
  rm -f "$newcrt"
  if [[ -e "$target" ]]; then
    echo "download failed or is not a valid CA certificate, $target is unchanged"
  else
    # an empty origin.crt is retried by the weekly update run
    : > "$target"
    echo "download failed or is not a valid CA certificate, $target is empty until the next update"
  fi
  return 1
}

cforigin() {
  mode=$1
  list_origincrt_domains=$(find ${cf_auth_origin_cert_dir} -type f -name 'origin.crt' -exec dirname {} \; 2>&1 | sed -e "s|${cf_auth_origin_cert_dir}/||g")
  if [[ "$list_origincrt_domains" && -d "${cf_auth_origin_cert_dir}" ]]; then
    for d in $list_origincrt_domains; do
      expiry=$(openssl x509 -enddate -noout -in "${cf_auth_origin_cert_dir}/${d}/origin.crt" | cut -d'=' -f2 | awk '{print $2 " " $1 " " $4}')
      epochExpirydate=$(date -d"${expiry}" +%s)
      epochToday=$(date +%s)
      secondsToExpire=$(echo ${epochExpirydate} - ${epochToday} | bc)
      daysToExpire=$(echo "${secondsToExpire} / 60 / 60 / 24" | bc)
      echo -e "------------------------------\n$d cloudflare authenticated origin cert expires in $daysToExpire days on $expiry"
      if [[ "$daysToExpire" -le '180' ]]; then
        if [[ "$mode" = 'check' ]]; then
          echo "at ${cf_auth_origin_cert_dir}/${d}/origin.crt"
        elif [[ "$mode" = 'update' ]]; then
          echo "updating $d cloudflare authenticated origin cert"
          echo "at ${cf_auth_origin_cert_dir}/${d}/origin.crt"
          cforigin_fetch "$cf_auth_origin_cert" "${cf_auth_origin_cert_dir}/${d}/origin.crt" -4 -q
          err=$?
          if [[ "$err" -eq '0' ]]; then
            echo "succesfully updated ${cf_auth_origin_cert_dir}/${d}/origin.crt"
            service nginx reload >/dev/null 2>&1
            expiry=$(openssl x509 -enddate -noout -in "${cf_auth_origin_cert_dir}/${d}/origin.crt" | cut -d'=' -f2 | awk '{print $2 " " $1 " " $4}')
            epochExpirydate=$(date -d"${expiry}" +%s)
            epochToday=$(date +%s)
            secondsToExpire=$(echo ${epochExpirydate} - ${epochToday} | bc)
            daysToExpire=$(echo "${secondsToExpire} / 60 / 60 / 24" | bc)
            echo -e "$d cloudflare authenticated origin cert now expires in $daysToExpire days on $expiry"
          else
            echo "failed to update ${cf_auth_origin_cert_dir}/${d}/origin.crt"
            cforigin_rc=1
          fi
        fi
      fi
    done
  else
    echo "no Cloudflare Authenticated Origin Pull Certs to update"
    echo "at ${cf_auth_origin_cert_dir}"
  fi
}

case "$1" in
  update )
    cforigin update
    cfauthorigin_cronsetup
    ;;
  check )
    cforigin check
    cfauthorigin_cronsetup
    ;;
  fetch )
    # fetch URL TARGET [wget options], used by nv, centmin.sh and acmetool.sh
    if [[ -z "$2" || "$3" != /* ]]; then
      echo "$0 fetch url /full/path/to/origin.crt"
      exit 1
    fi
    cforigin_fetch "${@:2}"
    exit
    ;;
  * )
    echo "$0 update"
    echo "$0 check"
    ;;
esac
exit "${cforigin_rc:-0}"
