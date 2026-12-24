#!/bin/bash
###############################################################
# nvwp: add a WordPress nginx vhost without prompts
# runs centmin.sh menu option 22 (inc/wpsetup.inc) through
# centmin-cli.sh addwpvhost with WP_NONINTERACTIVE='y': each answer
# menu 22 asks for comes from an option below or a CMWP_* variable
# (inc/wpsetup.inc lists them). /usr/bin/nvwp links to this file.
###############################################################
CUR_DIR=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/.." && pwd)
me=${0##*/}

. "$CUR_DIR/inc/site_install.inc" || exit 1

usage() {
  cat <<EOF
Usage: $me -d yourdomain.com -e admin@yourdomain.com [-s y|n|le|led|lelive|lelived]
       [-u ftpusername] [-c cacheenabler|cacheenabler-legacy|supercache|redis|fastcgicache]
       [-p phpslot]

  -d  domain name without www. (required)
  -e  WordPress admin email address (required)
  -s  SSL: y = self-signed (default), n = none, le or led = Letsencrypt
      staging cert, lelive or lelived = Letsencrypt live cert; led and
      lelived make HTTPS the default (Letsencrypt needs LETSENCRYPT_DETECT='y')
  -u  FTP username, required when Pure-FTPd is enabled (password auto generated)
  -c  cache: cacheenabler (latest Cache Enabler, default), cacheenabler-legacy
      (Cache Enabler 1.4.9, default when CACHE_ENABLER_LEGACY_CACHE='y'),
      supercache, redis or fastcgicache (needs WP_FASTCGI_CACHE='y')
  -p  PHP-FPM slot for the site i.e. 74 or 7.4, default the primary PHP

  other settings come from variables:
  CMWP_FTPPASS, CMWP_ADMINUSER + CMWP_ADMINPASS (default auto generated),
  CMWP_DISPLAYNAME, CMWP_SUBDIR, CMWP_WPLOGIN_PROTECT, CMWP_EXCLUDE_MOBILE,
  CMWP_THEME_RESPONSIVE, CMWP_CLASSIC_EDITOR, CMWP_AUTOPTIMIZE_GZIP, CMWP_LAZYLOAD

  examples:
  $me -d yourdomain.com -e admin@yourdomain.com -s y -u ftpusername
  $me -d yourdomain.com -e admin@yourdomain.com -s lelived -u ftpusername -c redis
  CMWP_SUBDIR=blog $me -d yourdomain.com -e admin@yourdomain.com -u ftpusername
EOF
  site_install_invalid
}

while getopts ":d:e:s:u:c:p:h" opt; do
  case "$opt" in
    d) CMWP_DOMAIN=$OPTARG ;;
    e) CMWP_EMAIL=$OPTARG ;;
    s) CMWP_SSL=$OPTARG ;;
    u) CMWP_FTPUSER=$OPTARG ;;
    c) CMWP_CACHE=$OPTARG ;;
    p) WP_PHPSLOT=$OPTARG ;;
    *) usage ;;
  esac
done
shift $((OPTIND - 1))
[[ $# -eq 0 && -n "$CMWP_DOMAIN" && -n "$CMWP_EMAIL" ]] || usage

export WP_NONINTERACTIVE=y CMWP_DOMAIN CMWP_EMAIL CMWP_SSL CMWP_FTPUSER CMWP_CACHE WP_PHPSLOT
exec "${CUR_DIR}/centmin-cli.sh" addwpvhost
