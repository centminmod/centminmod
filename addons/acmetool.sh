#!/bin/bash
###############################################################
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"
###############################################################
# written by George Liu (eva2000) centminmod.com
###############################################################
# variables
###############################################################
ACMEVER='1.1.1'
DT=$(date +"%d%m%y-%H%M%S")
ACMEDEBUG='n'
ACMEDEBUG_LOG='y'
ACMEBINARY='/root/.acme.sh/acme.sh'
ACMEGITURL='https://github.com/Neilpang/acme.sh.git'
ACMEBACKUPDIR='/usr/local/nginx/conf/acmevhostbackup'
ACMESH_BACKUPDIR='/home/acmesh-backups'
ACMECERTHOME='/root/.acme.sh/'
ACMETWO_API='n'
ACMETWOAPI_BRANCH='2'
ACME_MUSTSTAPLE='n'
# options for KEYLENGTH
# 2048, 3072, 4096, 8192, ec-256, ec-384
# ec-256 is issued as ec-384: acme.sh 3.1.8+ refuses new ec-256 keys
# default ECDSA P-384, the curve of Let's Encrypt's ECDSA root and
# intermediates. issue, reissue and reissue-only use the defaults;
# renew and renewall keep each cert's current key type and size, and leave
# ec-256 certs to acme.sh's own renewal, which moves them to ec-384.
# move existing certs to the defaults with: acmetool.sh keymigrate
KEYLENGTH='ec-384'
# renew certs this many days after issue (acme.sh --days). 30 leaves a
# 15 day margin on 45 day certs. acme.sh saves the value per cert and its
# cron renewals reuse it, so an existing cert keeps its old value until
# acmetool.sh issues it again with --days; the CA's ARI renewal window can
# still move a renewal earlier
RENEWDAYS='30'

# https://community.letsencrypt.org/t/the-acme-sh-will-change-default-ca-to-zerossl-on-august-1st-2021/144052
# set to default CA letsencrypt always
ACME_DEFAULT_CA='letsencrypt'
ACME_PREFERRED_CHAIN=' --preferred-chain "ISRG"'

# if set to yes, will issue and setup both RSA 3072bit +
# ECDSA P-384 SSL certificates as outlined at
# https://community.centminmod.com/posts/39989/
# RSA key size = KEYLENGTH if set to an RSA size in persistent
# config, else KEYLENGTH_DUAL_RSA. ECDSA key = KEYLENGTH_DUAL.
# An ECDSA KEYLENGTH set in persistent config turns DUALCERTS off
# (single ECDSA cert), as before
DUALCERTS='n'
KEYLENGTH_DUAL='ec-384'
KEYLENGTH_DUAL_RSA='3072'
ECC_ACMEHOMESUFFIXDUAL='_ecc'
ECC_SUFFIXDUAL='-ecc'
ECCFLAG_DUAL=' --ecc'

STAGING_OPT=' --staging --server letsencrypt_test'
CENTMINLOGDIR='/root/centminlogs'
USE_NGINXMAINEXTLOGFORMAT='n'
DIR_TMP='/svr-setup'
MAIN_HOSTNAMEVHOSTFILE='/usr/local/nginx/conf/conf.d/virtual.conf'
MAIN_HOSTNAMEVHOSTSSLFILE='/usr/local/nginx/conf/conf.d/virtual.ssl.conf'
MAIN_HOSTNAME=$(awk '/server_name / {print $2}' "$MAIN_HOSTNAMEVHOSTFILE" | awk 'gsub(";$"," ")')
OPENSSL_VERSION=$(ls -rt "$DIR_TMP" | awk '/openssl-1/' | grep -v 'tar.gz' | tail -1 | sed -e 's|openssl-||')
CLOUDFLARE_AUTHORIGINPULLCERT='https://gist.githubusercontent.com/centminmod/020e3580eb03f1c36ced83b94fe4e1c5/raw/origin.crt'
FORCE_IPVFOUR='y' # curl/wget commands through script force IPv4
###############################################################
# pushover API
# to ensure these settings persist DO NOT change them in this
# script but set these variables in persistent config file at
# /etc/centminmod/acmetool-config.ini
PUSHALERT='n'
papiurl=https://api.pushover.net/1/messages.json
# registered pushover.net users will find their Pushover email
# aliases for notifications at https://pushover.net/
pushover_email=''
###############################################################
# Cloudflare DNS API for DNS Mode
# https://github.com/Neilpang/acme.sh/tree/master/dnsapi
# login to your Cloudflare account to get your API Key in
# My Settings section of your account
# to ensure these settings persist DO NOT change them in this
# script but set these variables in persistent config file at
# /etc/centminmod/acmetool-config.ini
# set to CF_DNSAPI='y' and fill in CF_KEY and CF_EMAIL settings
CF_DNSAPI='n'
# global CF API Key
CF_KEY=''
CF_EMAIL=''
# new CF API Tokens
# need read access to Zone.Zone, and write access to Zone.DNS
# across all Zones
# Cloudflare Account ID from any of your Cloudflare domain's
# main dashboard's right side column listing
CF_Token=''
CF_Account_ID=''
###############################################################
UNATTENDED='y'
NOTICE='n'
CHECKVERSION='n'
SCRIPTCHECKURL='https://acmetool.centminmod.com'
###############################################################
# Settings for centmin.sh menu option 2 and option 22 for
# the details of the self-signed SSL certificate that is auto 
# generated. The default values where vhostname variable is 
# auto added based on what you input for your site name
# 
# -subj "/C=US/ST=California/L=Los Angeles/O=${vhostname}/OU=${vhostname}/CN=${vhostname}"
# 
# You can only customise the first 5 variables for 
# C = Country 2 digit code
# ST = state 
# L = Location as in city 
# 0 = organisation
# OU = organisational unit
# 
# if left blank # defaults to same as vhostname that is your domain
# if set it overrides that
SELFSIGNEDSSL_C='US'
SELFSIGNEDSSL_ST='California'
SELFSIGNEDSSL_L='Los Angeles'
SELFSIGNEDSSL_O=''
SELFSIGNEDSSL_OU=''
###############################################################

shopt -s expand_aliases
for g in "" e f; do
    alias ${g}grep="LC_ALL=C ${g}grep"  # speed-up grep, egrep, fgrep
done

CENTOSVER=$(awk '{ print $3 }' /etc/redhat-release)
SCRIPT_DIR=$(readlink -f $(dirname ${BASH_SOURCE[0]}))

#####################
checkver( ){
  LATESTVER=$(curl -s $SCRIPTCHECKURL | head -n1 | cut -c1-6| tr -d '\r')
  CURRENTVER=$ACMEVER
  if [[ "$CURRENTVER" != "$LATESTVER" ]]; then
    echo
    echo "------------------------------------------------------------------------------"
    echo "Version Check:"
    echo "------------------------------------------------------------------------------"
    echo "!!!  there maybe a newer version of $0 available  !!!"
    echo "https://community.centminmod.com/posts/34492/"
    echo "update using centmin.sh menu option 23 submenu option 2"
    echo
    echo "or via command: cmupdate"
    echo
    echo "Always ensure Current Version is higher or equal to Latest Version"
    echo "------------------------------------------------------------------------------"
    echo "Current acmetool.sh Version: $CURRENTVER"
    echo "Latest acmetool.sh Version: $LATESTVER"
    echo "------------------------------------------------------------------------------"
    echo
  fi
}

if [[ "$CHECKVERSION" = [yY] && "$UNATTENDED" != [yY] ]]; then
  checkver
fi

if [[ "$NOTICE" = [yY] && "$UNATTENDED" != [yY] ]]; then
  echo
  echo "-------------------------------------------------"
  echo "acmetool.sh is in beta testing phase"
  echo "please read & provide bug reports &"
  echo "feedback for this tool via the forums"
  echo "https://centminmod.com/acmetool"
  echo "-------------------------------------------------"
  echo
  read -ep "continue [y/n] ? " _proceed
  if [[ "$_proceed" != [yY] ]]; then
    echo
    echo "aborting..."
    echo
    exit
  fi
fi

if [ "$CENTOSVER" == 'release' ]; then
    CENTOSVER=$(awk '{ print $4 }' /etc/redhat-release | cut -d . -f1,2)
    if [[ "$(awk '{ print $4 }' /etc/redhat-release | cut -d . -f1)" = '7' ]]; then
        CENTOS_SEVEN='7'
    fi
fi

if [[ "$(awk '{ print $3 }' /etc/redhat-release | cut -d . -f1)" = '6' ]]; then
    CENTOS_SIX='6'
fi

if [ "$CENTOSVER" == 'Enterprise' ]; then
    CENTOSVER=$(awk '{ print $7 }' /etc/redhat-release)
    OLS='y'
fi

if [[ -f /etc/system-release && "$(awk '{print $1,$2,$3}' /etc/system-release)" = 'Amazon Linux AMI' ]]; then
    CENTOS_SIX='6'
fi

# ensure only el8+ OS versions are being looked at for alma linux, rocky linux
# oracle linux, vzlinux, circle linux, navy linux, euro linux
EL_VERID=$(awk -F '=' '/VERSION_ID/ {print $2}' /etc/os-release | sed -e 's|"||g' | cut -d . -f1)
if [ -f /etc/almalinux-release ] && [[ "$EL_VERID" -eq 8 || "$EL_VERID" -eq 9 || "$EL_VERID" -eq 10 ]]; then
  if [[ "$EL_VERID" -eq 10 ]]; then
    # Try $4 first (Kitten format), check if it's a valid version number
    CENTOSVER_TEST=$(awk '{ print $4 }' /etc/almalinux-release | cut -d . -f1)
    if [[ "$CENTOSVER_TEST" =~ ^[0-9]+$ ]]; then
      # $4 contains version (Kitten: "AlmaLinux release 10.0")
      CENTOSVER=$(awk '{ print $4 }' /etc/almalinux-release | cut -d . -f1,2)
      ALMALINUXVER=$(awk '{ print $4 }' /etc/almalinux-release | cut -d . -f1,2 | sed -e 's|\.|000|g')
    else
      # $4 is not numeric (Purple Lion: "AlmaLinux release 10.0 (Purple Lion)"), use $3
      CENTOSVER=$(awk '{ print $3 }' /etc/almalinux-release | cut -d . -f1,2)
      ALMALINUXVER=$(awk '{ print $3 }' /etc/almalinux-release | cut -d . -f1,2 | sed -e 's|\.|000|g')
    fi
  else
    # EL8/EL9 continue using $3
    CENTOSVER=$(awk '{ print $3 }' /etc/almalinux-release | cut -d . -f1,2)
    ALMALINUXVER=$(awk '{ print $3 }' /etc/almalinux-release | cut -d . -f1,2 | sed -e 's|\.|000|g')
  fi
  if [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '8' ]]; then
    CENTOS_EIGHT='8'
    ALMALINUX_EIGHT='8'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '9' ]]; then
    CENTOS_NINE='9'
    ALMALINUX_NINE='9'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '10' ]]; then
    CENTOS_TEN='10'
    ALMALINUX_TEN='10'
  fi
elif [ -f /etc/rocky-release ] && [[ "$EL_VERID" -eq 8 || "$EL_VERID" -eq 9 || "$EL_VERID" -eq 10 ]]; then
  CENTOSVER=$(awk '{ print $4 }' /etc/rocky-release | cut -d . -f1,2)
  ROCKYLINUXVER=$(awk '{ print $3 }' /etc/rocky-release | cut -d . -f1,2 | sed -e 's|\.|000|g')
  if [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '8' ]]; then
    CENTOS_EIGHT='8'
    ROCKYLINUX_EIGHT='8'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '9' ]]; then
    CENTOS_NINE='9'
    ROCKYLINUX_NINE='9'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '10' ]]; then
    CENTOS_TEN='10'
    ROCKYLINUX_TEN='10'
  fi
elif [ -f /etc/oracle-release ] && [[ "$EL_VERID" -eq 8 || "$EL_VERID" -eq 9 || "$EL_VERID" -eq 10 ]]; then
  CENTOSVER=$(awk '{ print $5 }' /etc/oracle-release | cut -d . -f1,2)
  if [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '8' ]]; then
    CENTOS_EIGHT='8'
    ORACLELINUX_EIGHT='8'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '9' ]]; then
    CENTOS_NINE='9'
    ORACLELINUX_NINE='9'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '10' ]]; then
    CENTOS_TEN='10'
    ORACLELINUX_TEN='10'
  fi
elif [ -f /etc/vzlinux-release ] && [[ "$EL_VERID" -eq 8 || "$EL_VERID" -eq 9 || "$EL_VERID" -eq 10 ]]; then
  CENTOSVER=$(awk '{ print $4 }' /etc/vzlinux-release | cut -d . -f1,2)
  if [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '8' ]]; then
    CENTOS_EIGHT='8'
    VZLINUX_EIGHT='8'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '9' ]]; then
    CENTOS_NINE='9'
    VZLINUX_NINE='9'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '10' ]]; then
    CENTOS_TEN='10'
    VZLINUX_TEN='10'
  fi
elif [ -f /etc/circle-release ] && [[ "$EL_VERID" -eq 8 || "$EL_VERID" -eq 9 || "$EL_VERID" -eq 10 ]]; then
  CENTOSVER=$(awk '{ print $4 }' /etc/circle-release | cut -d . -f1,2)
  if [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '8' ]]; then
    CENTOS_EIGHT='8'
    CIRCLELINUX_EIGHT='8'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '9' ]]; then
    CENTOS_NINE='9'
    CIRCLELINUX_NINE='9'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '10' ]]; then
    CENTOS_TEN='10'
    CIRCLELINUX_TEN='10'
  fi
elif [ -f /etc/navylinux-release ] && [[ "$EL_VERID" -eq 8 || "$EL_VERID" -eq 9 || "$EL_VERID" -eq 10 ]]; then
  CENTOSVER=$(awk '{ print $5 }' /etc/navylinux-release | cut -d . -f1,2)
  if [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '8' ]]; then
    CENTOS_EIGHT='8'
    NAVYLINUX_EIGHT='8'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '9' ]]; then
    CENTOS_NINE='9'
    NAVYLINUX_NINE='9'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '10' ]]; then
    CENTOS_TEN='10'
    NAVYLINUX_TEN='10'
  fi
elif [ -f /etc/el-release ] && [[ "$EL_VERID" -eq 8 || "$EL_VERID" -eq 9 || "$EL_VERID" -eq 10 ]]; then
  CENTOSVER=$(awk '{ print $3 }' /etc/el-release | cut -d . -f1,2)
  if [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '8' ]]; then
    CENTOS_EIGHT='8'
    EUROLINUX_EIGHT='8'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '9' ]]; then
    CENTOS_NINE='9'
    EUROLINUX_NINE='9'
  elif [[ "$(echo $CENTOSVER | cut -d . -f1)" -eq '10' ]]; then
    CENTOS_TEN='10'
    EUROLINUX_TEN='10'
  fi
fi

if [ ! -d "$DIR_TMP" ]; then
  mkdir -p "$DIR_TMP"
fi

if [ ! -d "$CENTMINLOGDIR" ]; then
  mkdir -p "$CENTMINLOGDIR"
fi

if [ ! -d "$ACMEBACKUPDIR" ]; then
  mkdir -p "$ACMEBACKUPDIR"
fi

if [ ! -d "$ACMESH_BACKUPDIR" ]; then
  mkdir -p "$ACMESH_BACKUPDIR"
fi

# tell a KEYLENGTH set in persistent config from the default (DUALCERTS below)
KEYLENGTH_DEFAULT="$KEYLENGTH"
KEYLENGTH=''

if [ -f "/etc/centminmod/custom_config.inc" ]; then
  # default is at /etc/centminmod/custom_config.inc
  dos2unix -q "/etc/centminmod/custom_config.inc"
  . "/etc/centminmod/custom_config.inc"
fi

# label for vhost setup status messages - omit the pure-ftpd wording when
# pure-ftpd is disabled (no FTP virtual user is created in that case)
if [[ "$PUREFTPD_DISABLED" = [yY] ]]; then
  FTPVHOST_LABEL="nginx vhost setup (pure-ftpd disabled)"
else
  FTPVHOST_LABEL="nginx vhost + pureftp virtual ftp user setup"
fi

if [ -f "/etc/centminmod/acmetool-config.ini" ]; then
  dos2unix -q "/etc/centminmod/acmetool-config.ini"
  . "/etc/centminmod/acmetool-config.ini"
fi

KEYLENGTH_CONFIG="$KEYLENGTH"
KEYLENGTH="${KEYLENGTH:-$KEYLENGTH_DEFAULT}"

# acme.sh 3.1.8+ refuses --keylength ec-256 (or a P-256 curve name) unless
# --force is given, and an issue with --force pins that cert to ec-256
# (Le_KeepKeylength), so an ec-256 setting in persistent config is issued as ec-384
case "$KEYLENGTH" in
  ec-256|prime256v1|secp256r1|P-256)
    echo "KEYLENGTH='$KEYLENGTH' is issued as ec-384 (acme.sh refuses new ec-256 keys)"
    KEYLENGTH='ec-384'
    KEYLENGTH_CONFIG='ec-384'
    ;;
esac
if [[ "$DUALCERTS" = [yY] ]]; then
  # dual certs = RSA cert issued with KEYLENGTH + ECDSA cert issued with
  # KEYLENGTH_DUAL. Keep an RSA KEYLENGTH set in persistent config, else use
  # KEYLENGTH_DUAL_RSA. An ECDSA KEYLENGTH set in persistent config keeps a
  # single ECDSA cert, as before
  case "$KEYLENGTH" in
    2048|3072|4096|8192) ;;
    *)
      if [[ "$KEYLENGTH_CONFIG" = ec-* ]]; then
        DUALCERTS='n'
      else
        KEYLENGTH="$KEYLENGTH_DUAL_RSA"
      fi
      ;;
  esac
fi
# KEYLENGTH_DUAL likewise, once DUALCERTS is settled
case "$KEYLENGTH_DUAL" in
  ec-256|prime256v1|secp256r1|P-256)
    if [[ "$DUALCERTS" = [yY] ]]; then
      echo "KEYLENGTH_DUAL='$KEYLENGTH_DUAL' is issued as ec-384 (acme.sh refuses new ec-256 keys)"
    fi
    KEYLENGTH_DUAL='ec-384'
    ;;
esac

if [[ "$FORCE_IPVFOUR" != [yY] ]]; then
  ipv_forceopt=""
  ipv_forceopt_wget=""
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
else
  ipv_forceopt='4'
  ipv_forceopt_wget=' -4'
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
fi

if [[ "$ACME_DEFAULT_CA" = 'buypass' ]]; then
  ACME_PREFERRED_CHAIN=''
  RENEWDAYS='160'
elif [[ "$ACME_DEFAULT_CA" != 'letsencrypt' ]]; then
  ACME_PREFERRED_CHAIN=''
fi

if [[ "$ACME_DEFAULT_CA" = 'letsencrypt' && "$(echo $ACME_PREFERRED_CHAIN | grep -io 'DST Root CA X3')" = 'DST Root CA X3' ]]; then
  # disable long chain support as letsencrypt no longer issues
  # long chain supported SSL certificates since Feb 8, 2024
  # https://blog.centminmod.com/2021/10/02/2425/centmin-mod-managing-letsencrypt-dst-root-ca-x3-certificate-expiration-on-centos-7/#finalexpiry
  ACME_PREFERRED_CHAIN=' --preferred-chain "ISRG"'
fi

###############################################################
# Setup Colours
black='\E[30;40m'
red='\E[31;40m'
green='\E[32;40m'
yellow='\E[33;40m'
blue='\E[34;40m'
magenta='\E[35;40m'
cyan='\E[36;40m'
white='\E[37;40m'

boldblack='\E[1;30;40m'
boldred='\E[1;31;40m'
boldgreen='\E[1;32;40m'
boldyellow='\E[1;33;40m'
boldblue='\E[1;34;40m'
boldmagenta='\E[1;35;40m'
boldcyan='\E[1;36;40m'
boldwhite='\E[1;37;40m'

Reset="tput sgr0"      #  Reset text attributes to normal
                       #+ without clearing screen.

cecho ()                     # Coloured-echo.
                             # Argument $1 = message
                             # Argument $2 = color
{
message=$1
color=$2
echo -e "$color$message" ; $Reset
return
}

###############################################################
# functions
#####################
if [[ "$ACMEDEBUG" = [yY] && "$ACMEDEBUG_LOG" = [nN] ]]; then
  ACMEDEBUG_OPT='--debug 2'
elif [[ "$ACMEDEBUG_LOG" = [yY] && "$ACMEDEBUG" = [nN] ]] || [[ "$ACMEDEBUG_LOG" = [yY] && "$ACMEDEBUG" = [yY] ]]; then
  ACMEDEBUG_OPT="--log ${CENTMINLOGDIR}/acmetool.sh-debug-log-$DT.log --log-level 2"
else
  ACMEDEBUG_OPT=""
fi

if [[ "$ACMETWO_API" = [yY] ]]; then
  ACME_APIENDPOINTTEST=""
  ACME_APIENDPOINT=""
  STAGING_OPT=' --staging --server letsencrypt_test'
else
  ACME_APIENDPOINTTEST=""
  ACME_APIENDPOINT=""
  STAGING_OPT=' --staging --server letsencrypt_test'
fi

if [[ "$ACME_MUSTSTAPLE" = [yY] ]]; then
  ACMEOCSP=' --ocsp'
else
  ACMEOCSP=''
fi

set_ecc_vars() {
if [[ "$KEYLENGTH" = 'ec-256' || "$KEYLENGTH" = 'ec-384' ]]; then
  ECCFLAG=' --ecc'
  ECC_SUFFIX='-ecc'
  ECC_ACMEHOMESUFFIX='_ecc'
else
  ECCFLAG=""
  ECC_SUFFIX=""
  ECC_ACMEHOMESUFFIX=""
fi
}
set_ecc_vars

# Global Cloudflare DNS acme.sh support routine
# if CF_DNSAPI_GLOBAL enabled for Cloudflare DNS mode, use Cloudflare API for setting
# up DNS mode validation via TXT DNS record creation
if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]] && [[ ! -z "$CF_KEY" && ! -z "$CF_Email" ]] && [[ -z "$CF_Token" && -z "$CF_Account_ID" ]]; then
  # if global api set and token not set
  export CF_Key="$CF_KEY"
  export CF_Email="$CF_EMAIL"
  DNSAPI_OPT_GLOBAL=' --dns dns_cf'
  sed -i "s|^#SAVED_CF_|SAVED_CF_|" "$ACMECERTHOME"account.conf
  sed -i "s|SAVED_CF_Key='.*|SAVED_CF_Key='$CF_KEY'|" "$ACMECERTHOME"account.conf
  sed -i "s|SAVED_CF_Email='.*|SAVED_CF_Email='$CF_EMAIL'|" "$ACMECERTHOME"account.conf
elif [[ "$CF_DNSAPI_GLOBAL" = [yY] ]] && [[ ! -z "$CF_Token" && ! -z "$CF_Account_ID" ]] && [[ -z "$CF_KEY" && -z "$CF_Email" ]]; then
  # if token set and global api not set
  export CF_Token="$CF_Token"
  export CF_Account_ID="$CF_Account_ID"
  DNSAPI_OPT_GLOBAL=' --dns dns_cf'
  sed -i "s|^#SAVED_CF_|SAVED_CF_|" "$ACMECERTHOME"account.conf
  sed -i "s|SAVED_CF_Token='.*|SAVED_CF_Token='$CF_Token'|" "$ACMECERTHOME"account.conf
  sed -i "s|SAVED_CF_Account_ID='.*|SAVED_CF_Account_ID='$CF_Account_ID'|" "$ACMECERTHOME"account.conf
elif [[ "$CF_DNSAPI_GLOBAL" = [yY] ]] && [[ ! -z "$CF_Token" && ! -z "$CF_Account_ID" ]] && [[ ! -z "$CF_KEY" && ! -z "$CF_Email" ]]; then
  # if both global api key and token set, prefer token api method
  export CF_Token="$CF_Token"
  export CF_Account_ID="$CF_Account_ID"
  DNSAPI_OPT_GLOBAL=' --dns dns_cf'
  sed -i "s|^#SAVED_CF_|SAVED_CF_|" "$ACMECERTHOME"account.conf
  sed -i "s|SAVED_CF_Token='.*|SAVED_CF_Token='$CF_Token'|" "$ACMECERTHOME"account.conf
  sed -i "s|SAVED_CF_Account_ID='.*|SAVED_CF_Account_ID='$CF_Account_ID'|" "$ACMECERTHOME"account.conf
else
  DNSAPI_OPT_GLOBAL=""
fi

  # extended custom nginx log format = main_ext for nginx amplify metric support
  # https://github.com/nginxinc/nginx-amplify-doc/blob/master/amplify-guide.md#additional-nginx-metrics
  if [ -f /usr/local/nginx/conf/nginx.conf ]; then
    if [[ "$USE_NGINXMAINEXTLOGFORMAT" = [yY] && "$(grep 'main_ext' /usr/local/nginx/conf/nginx.conf)" ]]; then
      NGX_LOGFORMAT='main_ext'
    else
      NGX_LOGFORMAT='combined'
    fi
  else
    NGX_LOGFORMAT='combined'
  fi

#####################
fix_acme_endpoint() {
  if [ -d /root/.acme.sh/ ]; then
    find /root/.acme.sh/ -type f -name "*.csr" | while read f; do
      configname=$(echo "$f" | sed -e 's|\.csr|\.conf|g')
      if [[ -f "$configname" && "$(grep "Le_API='https://acme-v01.api" $configname)" ]]; then
        echo "-------------------------------------------------------------"
        echo "Check Le_API variable in $configname"
        echo "-------------------------------------------------------------"
        echo
        grep '\.api' "$configname"
        echo
        echo "-------------------------------------------------------------"
        echo "Update Le_API in $configname"
        echo "-------------------------------------------------------------"
        echo
        sed -i "s|Le_API='https:\/\/acme-v01.api|Le_API='https:\/\/acme-v02.api|" "$configname"
        grep 'Le_API=' "$configname"
        echo
      fi
    done
  fi
}

#####################
listlogs() {
  echo
  echo "log files saved at ${CENTMINLOGDIR}"
  ls -lAhrt "${CENTMINLOGDIR}" | grep "${DT%??}"
  echo
}

#####################
check_cfdns_api() {
  echo "Verifying working Cloudflare DNS API Credentials"
  if [[ ! -z "$CF_KEY" && ! -z "$CF_Email" ]] && [[ -z "$CF_Token" && -z "$CF_Account_ID" ]]; then
    echo "CF Global API Key detected"
    cfapi_check=$(curl -${ipv_forceopt}sX GET "https://api.cloudflare.com/client/v4/zones" -H "X-Auth-Email: $CF_Email" -H "X-Auth-Key: $CF_KEY" -H "Content-Type: application/json" | jq -r '.success')
    if [[ "$cfapi_check" = 'true' ]]; then
      echo "Ok: CF Global API works"
      cflist_zones=$(curl -${ipv_forceopt}sX GET "https://api.cloudflare.com/client/v4/zones" -H "X-Auth-Email: $CF_Email" -H "X-Auth-Key: $CF_KEY" -H "Content-Type: application/json" | jq -r '.result[] | "\(.name) \(.id) \(.status) \(.paused)"')
      # get specific zone details
      # curl -${ipv_forceopt}sX GET "https://api.cloudflare.com/client/v4/zones/$CF_Zone_ID" -H "X-Auth-Email: $CF_Email" -H "X-Auth-Key: $CF_KEY" -H "Content-Type: application/json" | jq -r
    else
      echo "Error: CF Global API not working"
    fi

  elif [[ -z "$CF_KEY" && -z "$CF_Email" ]] && [[ ! -z "$CF_Token" && ! -z "$CF_Account_ID" ]]; then
    echo "CF API Tokens detected"
    cfapi_check=$(curl -${ipv_forceopt}sX GET "https://api.cloudflare.com/client/v4/user/tokens/verify" -H "Authorization: Bearer $CF_Token" -H "Content-Type:application/json" | jq -r '.success')
    if [[ "$cfapi_check" = 'true' ]]; then
      echo "Ok: CF API Token works"
    else
      echo "Error: CF API Token not working"
    fi
  else
    echo "No Cloudflare Global API Key or API Token detected"
  fi
}

#####################
check_domains() {
  if [ -d "${ACMECERTHOME}" ]; then
   echo "----------------------------------------------"
   echo "check domain DNS"
   echo "----------------------------------------------"
   for c in $(find /usr/local/nginx/conf/ssl/ -name '*-acme.cer' -o -name '*-acme-ecc.cer'); do 
     domain_tocheck=$(basename $c | sed -e 's|-acme.cer||' -e 's|-acme-ecc.cer||')
     echo "$domain_tocheck"
   done | uniq | while read d; do
                  domain_arecord=$(dig @8.8.8.8 A $d +short)
                  domain_aaaarecord=$(dig @8.8.8.8 AAAA $d +short)
                  echo "--------------------------------------------------------------------"
                  echo "Checking:    $d"
                  echo "A record:    ${domain_arecord:-not found}"
                  echo "AAAA record: ${domain_aaaarecord:-not found}"
                  if [[ "$domain_arecord" ]]; then
                      echo
                      echo "curl -${ipv_forceopt}Ivs https://${d} 2>&1 | grep -E 'Connected to|SSL connection using|subject:|start date:|expire date:'"
                      curl -${ipv_forceopt}Ivs https://${d} 2>&1 | grep -E 'Connected to|SSL connection using|subject:|start date:|expire date:' | sed -e 's|\*\s\s||g' -e 's|\*\s||g'
                  fi
                  if [[ "$domain_aaaarecord" ]]; then
                      echo
                      echo "curl -6Ivs https://${d} 2>&1 | grep -E 'Connected to|SSL connection using|subject:|start date:|expire date:'"
                      curl -6Ivs https://${d} 2>&1 | grep -E 'Connected to|SSL connection using|subject:|start date:|expire date:' | sed -e 's|\*\s\s||g' -e 's|\*\s||g'
                  fi
                  echo "--------------------------------------------------------------------"
                  echo
                done
  fi
}

#####################
checkdate() {
  if [ -d "${ACMECERTHOME}" ]; then
   echo "----------------------------------------------"
   echo "nginx installed"
   echo "----------------------------------------------"
   for c in $(find /usr/local/nginx/conf/ssl/ -name '*-acme.cer' -o -name '*-acme-ecc.cer'); do
    if [ -f $c ]; then
      expiry=$(openssl x509 -enddate -noout -in $c | cut -d'=' -f2 | awk '{print $2 " " $1 " " $4}')
      fingerprint=$(openssl x509 -fingerprint -noout -in $c | sed 's|:||g' | awk -F "=" '// {print $2}')
      epochExpirydate=$(date -d"${expiry}" +%s)
      epochToday=$(date +%s)
      secondsToExpire=$(echo ${epochExpirydate} - ${epochToday} | bc)
      daysToExpire=$(echo "${secondsToExpire} / 60 / 60 / 24" | bc)
      certDomain=$(openssl x509 -subject -noout -in $c | sed -n '/^subject/s/^.*CN=//p')
      checkRevokeCaa=$(curl --connect-timeout 1 -sX POST -d "fqdn=$certDomain" https://checkhost.unboundtest.com/checkhost | grep "because it is affected by" | wc -l)
      echo
      echo "$c"
      echo "SHA1 Fingerprint=${fingerprint}"
      echo "certificate expires in $daysToExpire days on $expiry"
      if [[ "$checkRevokeCaa" -eq 1 ]]; then
        echo "certificate should be renewed ASAP due to CAA bug"
        echo "https://community.letsencrypt.org/t/2020-02-29-caa-rechecking-bug/114591"
      fi
    fi
   done
   echo
   echo "----------------------------------------------"
   echo "acme.sh obtained"
   echo "----------------------------------------------"
   for ca in $(find ${ACMECERTHOME} -name '*.cer'| grep -E -v 'fullchain.cer|ca.cer'); do
    if [ -f $ca ]; then
      # cert info
      expiry=$(openssl x509 -enddate -noout -in $ca | cut -d'=' -f2 | awk '{print $2 " " $1 " " $4}')
      fingerprint=$(openssl x509 -fingerprint -noout -in $ca | sed 's|:||g' | awk -F "=" '// {print $2}')
      epochExpirydate=$(date -d"${expiry}" +%s)
      epochToday=$(date +%s)
      secondsToExpire=$(echo ${epochExpirydate} - ${epochToday} | bc)
      daysToExpire=$(echo "${secondsToExpire} / 60 / 60 / 24" | bc)
      certDomain=$(openssl x509 -subject -noout -in $c | sed -n '/^subject/s/^.*CN=//p')
      checkRevokeCaa=$(curl --connect-timeout 1 -sX POST -d "fqdn=$certDomain" https://checkhost.unboundtest.com/checkhost | grep "because it is affected by" | wc -l)
      echo
      echo "$ca"
      echo "SHA1 Fingerprint=${fingerprint}"
      conf=$(echo $ca | sed 's|.cer$|.conf|')
      if [[ "$(grep -q 'acme-staging.api' $conf; echo $?)" != '0' ]]; then
        echo "[ below certifcate transparency link is only valid ~1hr after issuance ]"
        echo "https://crt.sh/?sha1=${fingerprint}"
      fi
      echo "certificate expires in $daysToExpire days on $expiry"
      if [ -f "$conf" ]; then
        getauth_method=$(grep -i 'Le_Webroot' "$conf")
        echo "Letsencrypt validation method: $getauth_method"
      fi
      if [[ "$checkRevokeCaa" -eq 1 ]]; then
        echo "certificate should be renewed ASAP due to CAA bug"
        echo "https://community.letsencrypt.org/t/2020-02-29-caa-rechecking-bug/114591"
      fi
    fi
   done
  echo
  fi
}

#####################
check_dns() {
  vhostname_dns="$1"
  if [ ! -f /usr/bin/idn ]; then
    yum -q -y install libidn
  fi
    # if CHECKIDN = 0 then internationalized domain name which not supported by letsencrypt
    CHECKIDN=$(echo $vhostname_dns | idn | grep '^xn--' >/dev/null 2>&1; echo $?)
    if [[ "$CHECKIDN" = '0' ]]; then
      TOPLEVELCHECK=$(dig soa @8.8.8.8 $vhostname_dns | grep -v ^\; | grep SOA | awk '{print $1}' | sed 's/\.$//' | idn)
    else
      TOPLEVELCHECK=$(dig soa @8.8.8.8 $vhostname_dns | grep -v ^\; | grep SOA | awk '{print $1}' | sed 's/\.$//')
    fi
    if [[ "$TOPLEVELCHECK" = "$vhostname_dns" ]]; then
      # top level domain
      TOPLEVEL=y
    elif [[ -z "$TOPLEVELCHECK" ]]; then
      # vhost dns not setup
      TOPLEVEL=z
      if [[ "$(echo $vhostname_dns | grep -o "\." | wc -l)" -le '1' ]]; then
        TOPLEVEL=y
      else
        TOPLEVEL=n
      fi
    else
      # subdomain or non top level domain
      TOPLEVEL=n
    fi
}

#####################
backup_acme() {
  vhostbackupname="$1"
  \cp -af "${ACMECERTHOME}${vhostbackupname}${ECC_ACMEHOMESUFFIX}" "${ACMESH_BACKUPDIR}/${vhostbackupname}${ECC_ACMEHOMESUFFIX}-${DT}"
}

#####################
pushover_alert() {
  if [[ "$PUSHALERT" = [yY] ]]; then
    push_vhostname="$1"
    dnspush=$2
    dnslog=$3
    if [[ ! -z "$pushover_email" && ! -f "$dnslog" ]] && [[ "$dnspush" != 'dns' || "$dnspush" != 'dnscf' ]]; then
      acme_domainconf="${ACMECERTHOME}${push_vhostname}${ECC_ACMEHOMESUFFIX}/${push_vhostname}.conf"
      acmecreate_date=$(grep "^Le_CertCreateTimeStr" "$acme_domainconf" | cut -d '=' -f 2)
      acmenextrenew_date=$(grep "^Le_NextRenewTimeStr" "$acme_domainconf" | cut -d '=' -f 2)
      echo "
      $push_vhostname SSL Cert Created: $acmecreate_date
      $push_vhostname SSL Cert Next Renewal Date: $acmenextrenew_date
      "| mail -s "$push_vhostname SSL Cert Setup `date`" -r "$pushover_email" "$pushover_email"
    elif [[ -f "$dnslog" ]] && [[ "$dnspush" = 'dns' ]]; then
      cat "$dnslog" | grep -A30 'Add the following TXT record' | perl -pe 's/\x1b.*?[mGKH]//g' | sed 's/\[[^]]*\]//g' | grep -E -v 'Please be aware that you prepend|resulting subdomain|and retry again' | mail -s "$push_vhostname DNS Mode Validation Instructions `date`" -r "$pushover_email" "$pushover_email"
    elif [[ "$dnspush" = 'dnscf' ]]; then
      cat "$dnslog" | perl -pe 's/\x1b.*?[mGKH]//g' | sed 's/\[[^]]*\]//g' | grep -A60 'Verify each domain' | sed '/-----BEGIN CERTIFICATE-----/,/-----END CERTIFICATE-----/d' | mail -s "$push_vhostname DNS Mode Validation via Cloudflare API `date`" -r "$pushover_email" "$pushover_email"
    fi
  fi
}

#####################
acme_domains_list() {
  # domains with an acme.sh cert still set to renew: RSA certs are in
  # ${ACMECERTHOME}domain/, ECDSA certs in ${ACMECERTHOME}domain_ecc/
  for adl_dir in "${ACMECERTHOME}"*.*/; do
    adl_name=$(basename "$adl_dir")
    adl_name="${adl_name%_ecc}"
    if [ -f "${adl_dir}${adl_name}.conf" ]; then
      echo "$adl_name"
    fi
  done | sort -u
}

#####################
acme_confval() {
  # acme_confval <acme.sh domain conf> <key> prints the saved value
  grep -s "^${2}=" "$1" | tail -1 | cut -d '=' -f 2- | tr -d "'\""
}

#####################
acme_saved_method() {
  # acme_saved_method <acme.sh domain conf> sets asm_opt to the acme.sh options for the
  # order's saved validation method when it is one DNS API or one web root, else empties it.
  # Returns 1 when more than one is saved
  local asm_saved
  asm_opt=()
  asm_saved=$(acme_confval "$1" Le_Webroot | tr ',' '\n' | sort -u)
  case "$asm_saved" in
    *$'\n'*) return 1 ;;
    /*) asm_opt=(-w "$asm_saved") ;;
    dns_*) asm_opt=(--dns "$asm_saved") ;;
  esac
  return 0
}

#####################
acme_confset() {
  # acme_confset <acme.sh domain conf> <key> <value> saves a value the way
  # acme.sh does: key='value'
  if grep -q "^${2}=" "$1"; then
    sed -i "s|^${2}=.*|${2}='${3}'|" "$1"
  else
    echo "${2}='${3}'" >> "$1"
  fi
}

#####################
acme_ngx_served() {
  # acme_ngx_served <domain> sets an_rsa / an_ecc to 'y' when the domain's
  # nginx crt.key.conf serves its RSA / ECDSA acme.sh cert
  an_rsa='n'
  an_ecc='n'
  an_inc="/usr/local/nginx/conf/ssl/${1}/${1}.crt.key.conf"
  an_d="${1//./\\.}"
  if [ -f "$an_inc" ]; then
    grep -q "^[[:space:]]*ssl_certificate[[:space:]].*/${an_d}-acme\.cer;" "$an_inc" && an_rsa='y'
    grep -q "^[[:space:]]*ssl_certificate[[:space:]].*/${an_d}-acme-ecc\.cer;" "$an_inc" && an_ecc='y'
  fi
  return 0
}

#####################
acme_crtkeyinc_switchable() {
  # acme_crtkeyinc_switchable <crt.key.conf> <cert path prefix> <old suffix>
  # is true for a single cert include that serves the <old suffix> acme.sh
  # cert: the only include acme_crtkeyinc_paths switches between RSA and ECDSA
  acs_path="${2//./\\.}"
  [[ "$(grep -cs '^[[:space:]]*ssl_certificate[[:space:]]' "$1")" -eq 1 ]] && grep -q "^[[:space:]]*ssl_certificate[[:space:]].*${acs_path}-acme${3}\.cer;" "$1"
}

#####################
acme_cert_inuse() {
  # acme_cert_inuse <domain> <suffix> prints the nginx config lines, outside
  # comments, that use the domain's acme.sh cert (suffix: empty for RSA,
  # -ecc for ECDSA). True when there is one
  grep -rsF --include='*.conf' "/${1}-acme${2}.cer" /usr/local/nginx/conf | grep -v ':[[:space:]]*#'
}

#####################
acme_certkeylength() {
  # acme_certkeylength <cert file> prints the cert's key the way acme.sh
  # names key lengths: 2048, 3072 ... for RSA, ec-256, ec-384 ... for ECDSA
  ack_text=$(openssl x509 -in "$1" -noout -text 2>/dev/null)
  # OpenSSL 1.x-3.x: Public-Key: (384 bit)
  # OpenSSL 4.x ECDSA: Public-Key: (384 bit field, 192 bit security level)
  ack_bits=$(echo "$ack_text" | grep -m1 -o 'Public-Key: ([0-9]* bit' | grep -o '[0-9][0-9]*')
  if [[ -z "$ack_bits" ]]; then
    return 1
  fi
  if echo "$ack_text" | grep -q 'id-ecPublicKey'; then
    echo "ec-${ack_bits}"
  else
    echo "$ack_bits"
  fi
}

#####################
acme_keylength_existing() {
  # renew keeps the key type of the domain's existing acme.sh cert, preferring
  # the cert nginx serves, so it never switches a single cert site to another
  # key type. keymigrate changes key types. With DUALCERTS='y' a missing RSA
  # or ECDSA cert is ordered with the KEYLENGTH / KEYLENGTH_DUAL defaults
  ake_rsa="${ACMECERTHOME}${vhostname}/${vhostname}.conf"
  ake_ecc="${ACMECERTHOME}${vhostname}_ecc/${vhostname}.conf"
  ake_rsalen=""
  ake_ecclen=""
  if [ -f "$ake_rsa" ]; then
    # acme.sh reads an empty Le_Keylength as RSA 2048
    ake_rsalen=$(acme_confval "$ake_rsa" Le_Keylength)
    ake_rsalen="${ake_rsalen:-2048}"
  fi
  if [ -f "$ake_ecc" ]; then
    ake_ecclen=$(acme_confval "$ake_ecc" Le_Keylength)
  fi
  # acme.sh also takes the P-256 curve names for ec-256
  case "$ake_ecclen" in
    prime256v1|secp256r1|P-256) ake_ecclen='ec-256' ;;
  esac
  # an ECDSA conf left by an order that failed before acme.sh made its key
  # has no Le_Keylength: there is no ECDSA cert to keep
  if [[ "$ake_ecclen" != ec-* ]]; then
    ake_ecclen=""
  fi
  if [[ "$DUALCERTS" = [yY] ]]; then
    if [[ "$ake_rsalen" ]]; then
      KEYLENGTH="$ake_rsalen"
    fi
    if [[ "$ake_ecclen" ]]; then
      KEYLENGTH_DUAL="$ake_ecclen"
    fi
  else
    acme_ngx_served "$vhostname"
    if [[ "$ake_ecclen" && "$an_ecc" = 'y' && "$an_rsa" != 'y' ]]; then
      KEYLENGTH="$ake_ecclen"
    elif [[ "$ake_rsalen" && "$an_rsa" = 'y' ]]; then
      KEYLENGTH="$ake_rsalen"
    elif [[ "$ake_ecclen" ]] && [[ "$KEYLENGTH" = ec-* || -z "$ake_rsalen" ]]; then
      KEYLENGTH="$ake_ecclen"
    elif [[ "$ake_rsalen" ]]; then
      KEYLENGTH="$ake_rsalen"
    fi
  fi
  # the validation method of each order, before the hand-off below changes anything.
  # webroot-renew takes its web root from the command line
  ake_method=""
  ake_methoddual=""
  if [[ -z "$customwebroot" && "$CF_DNSAPI_GLOBAL" != [yY] ]]; then
    acme_renew_method "$KEYLENGTH" || exit 1
    ake_method="$arm_opt"
    if [[ "$DUALCERTS" = [yY] ]]; then
      acme_renew_method "$KEYLENGTH_DUAL" || exit 1
      ake_methoddual="$arm_opt"
    fi
  fi
  # an ec-256 cert this renew would order is left to acme.sh
  ake_ec256_skip=""
  ake_ec256_rc=0
  ake_ec256_added=""
  if [[ "$ake_ecclen" = 'ec-256' ]] && [[ "$DUALCERTS" = [yY] || "$KEYLENGTH" = 'ec-256' ]]; then
    acme_ec256_handoff
  fi
  set_ecc_vars
  echo "renew with existing key type: KEYLENGTH=$KEYLENGTH"
}

#####################
acme_renew_method() {
  # acme_renew_method <key length> sets arm_opt to the acme.sh options for the validation
  # method saved in the order renew replaces: acme.sh saves the one it is given over it,
  # and its cron job then uses that. Empty for the default web root, when there is no
  # order yet or its web root is gone. Returns 1 for an order renew can not repeat
  local arm_conf="$ake_rsa" arm_flag='' arm_alias=''
  arm_opt=""
  if [[ "$1" = ec-* ]]; then
    arm_conf="$ake_ecc"
    arm_flag=' --ecc'
  fi
  # renew orders no ec-256 cert with acme.sh 3.1.8+ (acme_ec256_handoff)
  if [[ "$arm_flag" && "$ake_ecclen" = 'ec-256' ]] && grep -qs '^_check_keylength()' "$ACMEBINARY"; then
    return 0
  fi
  if acme_saved_method "$arm_conf" && [[ "${asm_opt[0]}" = '-w' ]]; then
    # the pre-hook first corrects an order whose web root nginx no longer serves
    "$SCRIPT_DIR/../tools/pre-acme-hooks.sh" webroot-check "$vhostname" >/dev/null 2>&1
  fi
  if acme_saved_method "$arm_conf"; then
    if [[ "${asm_opt[0]}" = '--dns' ]]; then
      arm_alias=$(acme_confval "$arm_conf" Le_ChallengeAlias)
    elif [[ ! -d "${asm_opt[1]}" ]]; then
      return 0
    fi
    # an --issue without the saved challenge alias would clear it, and a path with a space
    # or another special character would not reach acme.sh as one word
    if [[ -z "$arm_alias" && "${asm_opt[1]}" != *[![:alnum:]._/-]* ]]; then
      arm_opt=" ${asm_opt[*]}"
      return 0
    fi
  fi
  echo "failed: renew can not repeat the validation of ${arm_conf%/*} (Le_Webroot='$(acme_confval "$arm_conf" Le_Webroot)'${arm_alias:+ with Le_ChallengeAlias $arm_alias}), nothing was changed"
  echo "renew it with: $ACMEBINARY --renew -d ${vhostname}${arm_flag}"
  return 1
}

#####################
acme_renew_vhost_check() {
  # acme_renew_vhost_check <domain>: renew never creates a site or an HTTPS vhost. It needs
  # <domain>.ssl.conf, or certificate lines in the <domain>.conf of an existing site
  local arv_conf="/usr/local/nginx/conf/conf.d/$1"
  if [[ "$1" = "$MAIN_HOSTNAME" || -f "${arv_conf}.ssl.conf" ]]; then
    return 0
  fi
  if [[ -d "/home/nginx/domains/$1/public" ]] && grep -qs ssl_certificate "${arv_conf}.conf"; then
    return 0
  fi
  echo "$1 has no HTTPS vhost ${arv_conf}.ssl.conf and renew does not create one: nothing was changed"
  echo "acme.sh's own cron job renews a certonly order. Remove a leftover one with: $ACMEBINARY --remove -d $1 (add --ecc for an ECDSA cert)"
  return 1
}

#####################
acme_ec256_handoff() {
  # acme.sh 3.1.8+ refuses to order an ec-256 key without --force, and an
  # --issue with another key length stops at the existing domain key. acme.sh's
  # own renewal (its cron job) moves an unpinned ec-256 cert to ec-384: it makes
  # the new key beside the old one, swaps it in only with the new cert, and
  # installs it with the cert's own CA, install paths and reload command. So
  # renew orders no ec-256 cert (ake_ec256_skip), clears the ec-256 pin
  # (Le_KeepKeylength) an --issue with --force saved, and says how the cert moves
  if ! grep -qs '^_check_keylength()' "$ACMEBINARY"; then
    # acme.sh before 3.1.8 still orders ec-256 keys
    return
  fi
  ake_ec256_skip='y'
  # acme.sh rewrites an installed key in place and keeps its mode, and older
  # acmetool.sh set installed keys to 0644
  ake_key=$(acme_confval "$ake_ecc" Le_RealKeyPath)
  if [[ "$ake_key" = /usr/local/nginx/conf/ssl/* && -f "$ake_key" ]]; then
    chmod 0600 "$ake_key"
  fi
  # acme.sh renews only the names saved in the cert's conf: renew stops before
  # a name it adds reaches the vhost (ake_ec256_added) and says how to reissue
  ake_saved=",$(acme_confval "$ake_ecc" Le_Domain),$(acme_confval "$ake_ecc" Le_Alt),"
  while read -r ake_d; do
    if [[ "$ake_d" && "$ake_saved" != *",${ake_d},"* ]]; then
      ake_ec256_added="$ake_ec256_added $ake_d"
    fi
  done <<< "$(echo "$DOMAIN_LIST" | tr ' ' '\n' | grep -v '^-d$')"
  if [[ "$ake_ec256_added" ]]; then
    echo "${vhostname}_ecc is an ECDSA 256 cert without:$ake_ec256_added"
    echo "acme.sh renews only its saved names, so renew stops here. Reissue it with:"
    if [[ "$customwebroot" ]]; then
      echo "$SCRIPT_DIR/acmetool.sh webroot-reissue $parse_domains $customwebroot live"
    else
      echo "$SCRIPT_DIR/acmetool.sh reissue $parse_domains live"
    fi
    ake_ec256_rc=1
    return
  fi
  if [[ "$(acme_confval "$ake_ecc" Le_KeepKeylength)" = '1' ]]; then
    if acme_confset "$ake_ecc" Le_KeepKeylength ''; then
      echo "${vhostname}_ecc: cleared its ec-256 pin (Le_KeepKeylength)"
    else
      echo "${vhostname}_ecc: failed to clear Le_KeepKeylength in $ake_ecc"
    fi
  fi
  # acme.sh renews a cert from the CA saved in its conf (Le_API), so a live
  # run points a cert from the staging CA to a live reissue instead
  ake_api=$(acme_confval "$ake_ecc" Le_API)
  case "$testcert" in
    live|lived|wplive|wplived)
      if [[ "$ake_api" = *staging* || "$ake_api" = *test* ]]; then
        echo "${vhostname}_ecc is an ECDSA 256 cert from the staging CA ($ake_api),"
        echo "acme.sh renews it from that CA. Issue a live ECDSA 384 cert with:"
        if [[ "$customwebroot" ]]; then
          echo "$SCRIPT_DIR/acmetool.sh webroot-reissue $vhostname $customwebroot live"
        else
          echo "$SCRIPT_DIR/acmetool.sh reissue-only $vhostname live"
        fi
        if [[ "$DUALCERTS" = [yY] ]]; then
          echo "this renew orders only the RSA cert"
        fi
        return
      fi
      ;;
  esac
  if [[ -z "$(acme_confval "$ake_ecc" Le_RealCertPath)$(acme_confval "$ake_ecc" Le_RealFullChainPath)" ]]; then
    echo "${vhostname}_ecc has no install paths in $ake_ecc: acme.sh renews it but"
    echo "copies it nowhere, as for a certonly cert. For nginx to serve it, run:"
    if [[ "$customwebroot" ]]; then
      echo "$SCRIPT_DIR/acmetool.sh webroot-reissue $vhostname $customwebroot live"
    else
      echo "$SCRIPT_DIR/acmetool.sh reissue $vhostname live"
    fi
  fi
  if ! crontab -l 2>/dev/null | grep -qs '^[^#]*acme\.sh.*--cron'; then
    echo "${vhostname}_ecc is an ECDSA 256 cert and root's crontab has no acme.sh"
    echo "cron job (add it with: $ACMEBINARY --install-cronjob). acme.sh renews it"
    echo "as ECDSA 384 when it is due, with its own CA and install paths:"
    echo "$ACMEBINARY --renew -d $vhostname --ecc"
    # a live run renews it now, a staging run never renews a live cert
    case "$testcert" in
      live|lived|wplive|wplived)
        "$ACMEBINARY" --renew -d "$vhostname" --ecc $ACMEDEBUG_OPT
        ake_ec256_rc=$?
        # acme.sh returns 2 for a cert that is not due yet. Any other failure
        # fails renew (ake_ec256_rc), as a failed acmetool order does
        if [[ "$ake_ec256_rc" = '2' ]]; then
          ake_ec256_rc=0
        elif [[ "$ake_ec256_rc" != '0' ]]; then
          echo "failed: $ACMEBINARY --renew -d $vhostname --ecc exited $ake_ec256_rc"
          echo "fix the cause, then run: $ACMEBINARY --renew -d $vhostname --ecc --force"
          echo "acmetool.sh renew may skip it: acme.sh skips a renewed cert until it is due"
        fi
        ;;
    esac
  else
    echo "${vhostname}_ecc is an ECDSA 256 cert: acme.sh's cron job renews it as"
    echo "ECDSA 384 when it is due, with its own CA and install paths. To move it now:"
    echo "$ACMEBINARY --renew -d $vhostname --ecc --force"
  fi
}

#####################
keymigrate_samekey() {
  # keymigrate_samekey <acme.sh domain conf> <new key length> <ecc flag>
  # same key type, new size. acme.sh makes a key of the saved Le_Keylength
  # when the domain key is missing, on its cron renewals and on acmetool.sh
  # issues alike, so the key is moved aside. Le_ForceNewDomainKey is not used:
  # only acme.sh --renew reads it and acme.sh keeps it set, making a new key
  # at every later renewal
  kss_dir=$(dirname "$1")
  kss_name=$(basename "$kss_dir")
  kss_key="${kss_dir}/${km_d}.key"
  kss_cur=$(acme_certkeylength "${kss_dir}/${km_d}.cer")
  if [[ -z "$kss_cur" ]]; then
    echo "  skip: $kss_name has no issued cert"
    return 0
  fi
  # acme.sh rewrites an installed key in place and keeps its mode, and older
  # acmetool.sh set installed keys to 0644
  kss_inst=$(acme_confval "$1" Le_RealKeyPath)
  if [[ "$km_live" = 'live' && "$kss_inst" = /usr/local/nginx/conf/ssl/* && -f "$kss_inst" ]]; then
    chmod 0600 "$kss_inst"
  fi
  if [[ "$kss_cur" = "$2" ]]; then
    echo "  ok: $kss_name cert key is $2"
    return 0
  fi
  if [[ ! -f "$kss_key" && "$(acme_confval "$1" Le_Keylength)" = "$2" ]]; then
    echo "  pending: $kss_name $kss_cur -> $2, acme.sh makes the new key at its next renewal"
  else
    echo "  $kss_name: $kss_cur -> $2 with a new key at its next acme.sh renewal"
    if [[ "$km_live" != 'live' ]]; then
      return 0
    fi
    if ! cp -a "$1" "${1}-keymigrate-${DT}.bak"; then
      echo "  failed: backup of $1"
      return 1
    fi
    # move aside the key, its CSR (acme.sh would sign the old CSR again) and
    # any key acme.sh made ahead of time for the old size
    for kss_f in "$kss_key" "${kss_dir}/${km_d}.csr" "${kss_key}.next"; do
      if [ -f "$kss_f" ] && ! mv -f "$kss_f" "${kss_f}-keymigrate-${DT}.bak"; then
        echo "  failed: moving $kss_f aside"
        return 1
      fi
    done
    if ! acme_confset "$1" Le_Keylength "$2"; then
      echo "  failed: saving Le_Keylength='$2' in $1"
      return 1
    fi
  fi
  if [[ "$km_live" = 'live' && "$km_when" = 'now' ]]; then
    echo "  renew now: $ACMEBINARY --renew --force -d ${km_d}${3}"
    if ! "$ACMEBINARY" --renew --force -d "$km_d"${3}; then
      echo "  failed: renewal of $kss_name, acme.sh retries it at its next cron run"
      return 1
    fi
  fi
  return 0
}

#####################
keymigrate_remove() {
  # keymigrate_remove <ecc flag> stops renewing the unused cert, files are kept
  if [[ "$1" ]]; then
    kr_suffix='-ecc'
  else
    kr_suffix=''
  fi
  if acme_cert_inuse "$km_d" "$kr_suffix" >/dev/null; then
    echo "  keep renewing ${km_d}-acme${kr_suffix}.cer, nginx config still uses it:"
    acme_cert_inuse "$km_d" "$kr_suffix" | sed 's/^/    /'
    return 0
  fi
  echo "  stop renewing the unused acme.sh cert: $ACMEBINARY --remove -d ${km_d}${1}"
  if [[ "$km_live" = 'live' ]]; then
    "$ACMEBINARY" --remove -d "$km_d"${1}
  fi
}

#####################
keymigrate_switch_drop() {
  # stop renewing the new acme.sh cert of a failed switch, so renew keeps the
  # current cert and a later keymigrate run can retry the switch
  if [ -f "$km_tconf" ]; then
    "$ACMEBINARY" --remove -d "$km_d"${ECCFLAG}
  fi
}

#####################
keymigrate_switch() {
  # keymigrate_switch <old acme.sh domain conf> <old ecc flag>
  # RSA <-> ECDSA is a new acme.sh cert in the other domain folder, so it
  # needs a new cert order now. Then nginx is switched over and the old
  # cert is no longer renewed
  kms_name=$(basename "$(dirname "$1")")
  kms_nextrenew=$(acme_confval "$1" Le_NextRenewTime)
  if [[ "$km_when" = 'due' ]]; then
    if [[ ! "$kms_nextrenew" =~ ^[0-9]+$ ]]; then
      echo "  skip: $kms_name has no saved renewal time, switch it without due"
      return 0
    fi
    if [[ "$(date +%s)" -lt "$(( kms_nextrenew - 7*86400 ))" ]]; then
      echo "  pending: switch to $KEYLENGTH from 7 days before its renewal on $(acme_confval "$1" Le_NextRenewTimeStr)"
      return 0
    fi
  fi
  kms_api=$(acme_confval "$1" Le_API)
  if [[ "$kms_api" = *staging* || "$kms_api" = *test* ]]; then
    echo "  skip: the current cert is a staging (test) cert, issue a live cert with:"
    echo "  $SCRIPT_DIR/acmetool.sh reissue-only $km_d live"
    return 0
  fi
  # the new cert order carries over only the domains, the validation method
  # and the CA: leave certs with other saved acme.sh settings to a reissue
  for kms_k in Le_ChallengeAlias Le_LocalAddress Le_PostHook Le_RenewHook Le_DeployHook Le_Certificate_Profile Le_Valid_From Le_Valid_To Le_ExtKeyUse; do
    if [[ "$(acme_confval "$1" "$kms_k")" ]]; then
      echo "  skip: $kms_name has $kms_k set, which the switch does not carry over, reissue with:"
      echo "  $SCRIPT_DIR/acmetool.sh reissue-only $km_d live"
      return 0
    fi
  done
  acme_saved_method "$1"
  kms_validate=("${asm_opt[@]}")
  if [[ "${#kms_validate[@]}" -eq 0 ]]; then
    echo "  skip: validation method '$(acme_confval "$1" Le_Webroot)' is not automated, reissue with:"
    echo "  $SCRIPT_DIR/acmetool.sh reissue-only $km_d live"
    return 0
  fi
  kms_domains=(-d "$km_d")
  kms_alt=$(acme_confval "$1" Le_Alt)
  if [[ "$kms_alt" && "$kms_alt" != 'no' ]]; then
    IFS=',' read -r -a kms_alts <<< "$kms_alt"
    for kms_a in "${kms_alts[@]}"; do
      kms_domains+=(-d "$kms_a")
    done
  fi
  kms_server=()
  if [[ "$kms_api" ]]; then
    kms_server=(--server "$kms_api")
  fi
  kms_ssl="/usr/local/nginx/conf/ssl/${km_d}/${km_d}"
  kms_inc="${kms_ssl}.crt.key.conf"
  if [[ "$ECC_SUFFIX" ]]; then
    kms_oldsuffix=''
  else
    kms_oldsuffix='-ecc'
  fi
  # acme_crtkeyinc_paths only switches a single cert include of the old
  # cert: check that before the cert order
  if ! acme_crtkeyinc_switchable "$kms_inc" "$kms_ssl" "$kms_oldsuffix"; then
    echo "  skip: $kms_inc is not a single cert include of ${km_d}-acme${kms_oldsuffix}.cer, switch it by hand"
    return 0
  fi
  if [ -f "$km_tconf" ] && [[ "$(acme_confval "$km_tconf" Le_CertCreateTime)" ]]; then
    echo "  skip: $(dirname "$km_tconf") already holds an issued $KEYLENGTH acme.sh cert that nginx does not serve."
    echo "  check it, stop renewing it with: $ACMEBINARY --remove -d ${km_d}${ECCFLAG}"
    echo "  then run keymigrate for $km_d again"
    return 0
  fi
  echo "  switch to a new $KEYLENGTH cert now (new cert order)"
  if [[ "$km_live" != 'live' ]]; then
    return 0
  fi
  # a broken nginx config would fail the switch after the cert order: check first
  if ! /usr/local/sbin/nginx -t >/dev/null 2>&1; then
    echo "  failed: nginx -t fails, fix the nginx config first"
    return 1
  fi
  echo "${ACMEBINARY}${ACMEOCSP} --force --issue ${kms_domains[*]} ${kms_server[*]} --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $km_d\" ${kms_validate[*]} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
  if ! "$ACMEBINARY"${ACMEOCSP} --force --issue "${kms_domains[@]}" "${kms_server[@]}" --days "$RENEWDAYS" --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $km_d" "${kms_validate[@]}" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}; then
    echo "  failed: $KEYLENGTH cert order for $km_d, nginx and the current cert are unchanged"
    keymigrate_switch_drop
    return 1
  fi
  kms_irc=0
  "$ACMEBINARY" --installcert -d "$km_d" --certpath "${kms_ssl}-acme${ECC_SUFFIX}.cer" --keypath "${kms_ssl}-acme${ECC_SUFFIX}.key" --capath "${kms_ssl}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "${kms_ssl}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG} || kms_irc=$?
  # acme.sh writes the key before a later install step can fail
  if [ -f "${kms_ssl}-acme${ECC_SUFFIX}.key" ]; then
    chmod 0600 "${kms_ssl}-acme${ECC_SUFFIX}.key"
  fi
  if [[ "$kms_irc" != '0' ]]; then
    echo "  failed: installing the new $KEYLENGTH cert for $km_d, nginx and the current cert are unchanged"
    keymigrate_switch_drop
    return 1
  fi
  if ! cp -a "$kms_inc" "${kms_inc}-keymigrate-${DT}.bak"; then
    echo "  failed: backup of $kms_inc, nginx and the current cert are unchanged"
    keymigrate_switch_drop
    return 1
  fi
  vhostname="$km_d"
  acme_crtkeyinc_paths
  if acme_crtkeyinc_switchable "$kms_inc" "$kms_ssl" "$ECC_SUFFIX" && /usr/local/sbin/nginx -t >/dev/null 2>&1 && /usr/bin/ngxreload; then
    echo "  switched nginx to the $KEYLENGTH cert"
    keymigrate_remove "$2"
    return
  fi
  echo "  failed: nginx not switched to the $KEYLENGTH cert"
  if \cp -af "${kms_inc}-keymigrate-${DT}.bak" "$kms_inc" && /usr/local/sbin/nginx -t >/dev/null 2>&1 && /usr/bin/ngxreload; then
    echo "  restored $kms_inc and stopped renewing the new $KEYLENGTH acme.sh cert"
    keymigrate_switch_drop
  else
    echo "  ERROR: restoring $kms_inc from ${kms_inc}-keymigrate-${DT}.bak or reloading nginx failed: check nginx now"
    echo "  both acme.sh certs are kept renewing"
  fi
  return 1
}

#####################
keymigrate_domain() {
  # keymigrate_domain <domain>: move the domain's acme.sh cert(s) to the current
  # KEYLENGTH / DUALCERTS (KEYLENGTH + KEYLENGTH_DUAL) settings
  km_d="$1"
  km_rsaconf="${ACMECERTHOME}${km_d}/${km_d}.conf"
  km_eccconf="${ACMECERTHOME}${km_d}_ecc/${km_d}.conf"
  km_rsalen=""
  km_ecclen=""
  if [ -f "$km_rsaconf" ]; then
    km_rsalen=$(acme_confval "$km_rsaconf" Le_Keylength)
    km_rsalen="${km_rsalen:-2048}"
  fi
  if [ -f "$km_eccconf" ]; then
    km_ecclen=$(acme_confval "$km_eccconf" Le_Keylength)
  fi
  # which acme.sh cert(s) nginx serves for the domain
  acme_ngx_served "$km_d"
  km_ngxrsa="$an_rsa"
  km_ngxecc="$an_ecc"
  echo
  echo "$km_d acme.sh certs: RSA=${km_rsalen:-none} ECDSA=${km_ecclen:-none} nginx serves: RSA=$km_ngxrsa ECDSA=$km_ngxecc"
  if [[ -z "$km_rsalen" && -z "$km_ecclen" ]]; then
    echo "  skip: no acme.sh cert set to renew for $km_d"
    return 0
  fi
  if [[ "$DUALCERTS" = [yY] ]]; then
    if [[ "$km_rsalen" && "$km_ecclen" ]]; then
      kmd_rc=0
      keymigrate_samekey "$km_rsaconf" "$KEYLENGTH" '' || kmd_rc=1
      keymigrate_samekey "$km_eccconf" "$KEYLENGTH_DUAL" ' --ecc' || kmd_rc=1
      return "$kmd_rc"
    fi
    echo "  skip: DUALCERTS='y' needs both RSA and ECDSA certs, add the missing one with:"
    echo "  $SCRIPT_DIR/acmetool.sh reissue-only $km_d live"
    return 0
  fi
  # single cert: t* = KEYLENGTH key type, o* = the other key type
  if [[ "$KEYLENGTH" = ec-* ]]; then
    km_tconf="$km_eccconf"; km_tlen="$km_ecclen"; km_tngx="$km_ngxecc"; km_tflag=' --ecc'
    km_oconf="$km_rsaconf"; km_olen="$km_rsalen"; km_ongx="$km_ngxrsa"; km_oflag=''
  else
    km_tconf="$km_rsaconf"; km_tlen="$km_rsalen"; km_tngx="$km_ngxrsa"; km_tflag=''
    km_oconf="$km_eccconf"; km_olen="$km_ecclen"; km_ongx="$km_ngxecc"; km_oflag=' --ecc'
  fi
  if [[ "$km_tngx" = 'y' && "$km_ongx" = 'y' ]]; then
    echo "  skip: nginx serves RSA + ECDSA certs but DUALCERTS is not 'y'"
  elif [[ "$km_tlen" && "$km_ongx" != 'y' ]]; then
    keymigrate_samekey "$km_tconf" "$KEYLENGTH" "$km_tflag" || return 1
    if [[ "$km_olen" && "$km_tngx" = 'y' ]]; then
      keymigrate_remove "$km_oflag"
    fi
  elif [[ "$km_olen" && "$km_ongx" = 'y' ]]; then
    keymigrate_switch "$km_oconf" "$km_oflag"
    return
  elif [[ "$km_olen" ]]; then
    echo "  skip: no nginx ${km_d}.crt.key.conf serves this acme.sh cert, switching to $KEYLENGTH is not automated"
  fi
  return 0
}

#####################
keymigrate() {
  # keymigrate [domain|all] [live] [now|due]
  # a dry run unless live. A new key size of the same key type takes effect
  # at the cert's next acme.sh renewal, or right away with now. A switch
  # between RSA and ECDSA orders the new cert right away, or with due only
  # from 7 days before the current cert's renewal: due is for a daily cron job
  # acmetool.sh keymigrate all live due
  km_target="${1:-all}"
  km_live="$2"
  km_when="$3"
  if [[ "$km_live" != '' && "$km_live" != 'live' ]] || [[ "$km_when" != '' && "$km_when" != 'now' && "$km_when" != 'due' ]]; then
    echo "unknown keymigrate option: use keymigrate [domain|all] [live] [now|due]"
    return 1
  fi
  if [[ "$DUALCERTS" = [yY] ]]; then
    echo "key settings: DUALCERTS='y' RSA KEYLENGTH=$KEYLENGTH + ECDSA KEYLENGTH_DUAL=$KEYLENGTH_DUAL"
  else
    echo "key settings: single cert KEYLENGTH=$KEYLENGTH"
  fi
  if [[ "$km_live" != 'live' ]]; then
    echo "dry run: nothing is changed, add live to apply"
  fi
  km_failed=0
  if [[ "$km_target" = 'all' ]]; then
    for km_name in $(acme_domains_list); do
      keymigrate_domain "$km_name" || km_failed=$((km_failed + 1))
    done
  else
    keymigrate_domain "$km_target" || km_failed=1
  fi
  echo
  if [[ "$km_failed" -gt 0 ]]; then
    echo "keymigrate: $km_failed domain(s) failed, see the messages above"
    return 1
  fi
  return 0
}

#####################
renew_all() {
  # renew mode: the argument, else the caller's testcert (live, lived or empty)
  is_live="${1:-$testcert}"
  for d in $(acme_domains_list) ; do
    (
      if [[ "$is_live" ]]; then
        "$SCRIPT_DIR/acmetool.sh" renew "$d" "$is_live"
      else
        "$SCRIPT_DIR/acmetool.sh" renew "$d"
      fi
    )
  done
}

#####################
getuseragent() {
  _dnsagent=$1
  # build Centmin Mod's identifying letsencrypt user agent
  # --user-agent=
  if [[ "$CENTOS_SIX" -eq '6' ]]; then
    LE_OSVER=centos6
  elif [[ "$CENTOS_SEVEN" -eq '7' ]]; then
    LE_OSVER=centos7
  elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
    LE_OSVER=el8
  elif [[ "$CENTOS_NINE" -eq '9' ]]; then
    LE_OSVER=el9
  elif [[ "$CENTOS_TEN" -eq '10' ]]; then
    LE_OSVER=el10
  fi
  if [[ "$_dnsagent" != 'dns' ]]; then
    LE_USERAGENT="centminmod-$LE_OSVER-acmesh-webroot"
  else
    LE_USERAGENT="centminmod-$LE_OSVER-acmesh-dns"
  fi
}

#####################
reloadcmd_setup() {
  if [ ! -f "${ACMECERTHOME}reload.sh" ]; then
  echo
  echo "setup ${ACMECERTHOME}reload.sh"
cat > "${ACMECERTHOME}reload.sh" <<EOF
#/bin/bash
pwd
cat ${vhostname}.cer > "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
cat ${vhostname}.key > "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
cat ${vhostname}.ca >> "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
cat fullchain.cer > "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.cer"
if [ -f /usr/bin/ngxreload ]; then
  /usr/bin/ngxreload
fi
EOF
  chmod +x "${ACMECERTHOME}reload.sh"
  echo
  fi
}

#####################
split_domains() {
  parse_domains="$1"
  echo "$parse_domains"| awk '/\,/';
  D_ERR=$?
  if [[ "$D_ERR" = '0' ]]; then
    SAN=1
    DOMAIN_LIST="$(echo "$parse_domains"| sed -e 's|\s||g' | sed -e 's|,| -d |g')"
    vhostname=$(echo "$parse_domains"| awk -F ',' '{print $1}')
    # if checkidn_vhost = 0 then internationalized domain name
    checkidn_splitvhost=$(echo $vhostname | idn | grep '^xn--' >/dev/null 2>&1; echo $?)
    if [[ "$checkidn_splitvhost" = '0' ]]; then
      DOMAIN_LIST=$(echo $DOMAIN_LIST | idn)
      vhostname=$(echo $vhostname | idn)
    fi
    DOMAIN_LISTNGX="$(echo "$parse_domains"| sed -e 's|,| |g')"
    # add www.<vhost> once: the domain list can already hold it
    [[ " $DOMAIN_LISTNGX " = *" www.$vhostname "* ]] || DOMAIN_LISTNGX="$DOMAIN_LISTNGX www.$vhostname"
    # take only 1st entry for nginx vhost
  else
    SAN=0
    DOMAIN_LIST="$parse_domains"
    vhostname="$parse_domains"
    # if checkidn_vhost = 0 then internationalized domain name
    checkidn_splitvhost=$(echo $vhostname | idn | grep '^xn--' >/dev/null 2>&1; echo $?)
    if [[ "$checkidn_splitvhost" = '0' ]]; then
      DOMAIN_LIST=$(echo $DOMAIN_LIST | idn)
      vhostname=$(echo $vhostname | idn)
    fi
  fi
}

#####################
nvcheck() {
  if [ ! -h /usr/bin/nv ]; then
    rm -rf /usr/bin/nv
    if [ -f /usr/local/src/centminmod/tools/nv.sh ]; then
      ln -s /usr/local/src/centminmod/tools/nv.sh /usr/bin/nv
    fi
    chmod +x /usr/bin/nv
  fi
}

#####################
vhostsetup() {
  vhost_domain="$1"
  HTTPSONLY="$2"
  if [ ! -f /usr/bin/pwgen ]; then
    yum -y -q install pwgen
  fi
  ftpusername=$(/usr/bin/pwgen -s 15 1)
  # only pass -u (which makes nv install/enable pure-ftpd and create an FTP
  # user) when pure-ftpd is not disabled. nv treats -u as an explicit opt-in
  # and flips PUREFTPD_DISABLED=n internally, so omitting it is the only way
  # to honor PUREFTPD_DISABLED=y here. PUREFTPD_DISABLED is sourced from
  # /etc/centminmod/custom_config.inc earlier in this script.
  ftparg=""
  if [[ "$PUREFTPD_DISABLED" != [yY] ]]; then
    ftparg="-u ${ftpusername}"
  fi
  if [ -f /usr/bin/nv ]; then
    echo
    if [[ "$vhost_domain" = "$MAIN_HOSTNAME" ]]; then
      # check if vhost domain name is the registered main server hostname first
      # create main vhost's ssl vhost config file
      sslvhostsetup_mainhostname "$vhost_domain"
    else
      if [[ "$HTTPSONLY" = 'https' ]]; then
        echo "/usr/bin/nv -d "${vhost_domain}" -s ydle ${ftparg}"
        /usr/bin/nv -d "${vhost_domain}" -s ydle ${ftparg}
      else
        echo "/usr/bin/nv -d "${vhost_domain}" -s y ${ftparg}"
        /usr/bin/nv -d "${vhost_domain}" -s y ${ftparg}
      fi
      # initiate the autoprotect.sh include file generation
      # after nginx vhost is created
      if [ -f /usr/local/src/centminmod/tools/autoprotect.sh ]; then
        /usr/local/src/centminmod/tools/autoprotect.sh >/dev/null 2>&1
      fi
    fi # MAIN_HOSTNAME CHECK
    echo
  else
    echo
    echo "/usr/bin/nv not found"
    echo
  fi
}
#####################
set_default_ca() {
  cecho "-----------------------------------------------------" $boldgreen
  echo "set default acme.sh CA to $ACME_DEFAULT_CA:"
  echo "acme.sh --set-default-ca --server $ACME_DEFAULT_CA"
  "$ACMEBINARY" --set-default-ca --server "$ACME_DEFAULT_CA"
}

#####################
install_acme() {
  echo
  cecho "-----------------------------------------------------" $boldgreen
  echo "installing acme.sh client..."
  cecho "-----------------------------------------------------" $boldgreen
  mkdir -p /root/tools
  cd /root/tools
  if [ ! -d acme.sh ]; then
    if [[ "$ACMETWO_API" = [yY] ]]; then
      git clone -b "$ACMETWOAPI_BRANCH" "$ACMEGITURL"
    else
      git clone "$ACMEGITURL"
    fi
    cd acme.sh
  elif [ -d acme.sh/.git ]; then
      rm -rf acme.sh
    if [[ "$ACMETWO_API" = [yY] ]]; then
      git clone -b "$ACMETWOAPI_BRANCH" "$ACMEGITURL"
    else
      git clone "$ACMEGITURL"
    fi
    cd acme.sh
  fi
  if [[ "$EMAIL" ]]; then
  ./acme.sh --install --days $RENEWDAYS --accountemail "$EMAIL"
  else
  ./acme.sh --install --days $RENEWDAYS
  fi
  if [ -f "${ACMECERTHOME}acme.sh.env" ]; then
    . "${ACMECERTHOME}acme.sh.env"
  fi
  "$ACMEBINARY" -h
  echo
  set_default_ca
  fix_acme_endpoint
  cecho "-----------------------------------------------------" $boldgreen
  echo "check acme auto renew cronjob setup: "
  cecho "-----------------------------------------------------" $boldgreen
  crontab -l | grep acme.sh
  cecho "-----------------------------------------------------" $boldgreen
  echo "acme.sh installed"
  cecho "-----------------------------------------------------" $boldgreen
}

#####################
update_acme() {
  QUITEOUTPUT=$1
  echo
  cecho "-----------------------------------------------------" $boldgreen
  echo "updating acme.sh client..."
  cecho "-----------------------------------------------------" $boldgreen
  mkdir -p /root/tools
  cd /root/tools
  if [ ! -d acme.sh ]; then
    if [[ "$ACMETWO_API" = [yY] ]]; then
      git clone -b "$ACMETWOAPI_BRANCH" "$ACMEGITURL"
    else
      git clone "$ACMEGITURL"
    fi
    cd acme.sh
  elif [ -d acme.sh/.git ]; then
      rm -rf acme.sh
    if [[ "$ACMETWO_API" = [yY] ]]; then
      git clone -b "$ACMETWOAPI_BRANCH" "$ACMEGITURL"
    else
      git clone "$ACMEGITURL"
    fi
    cd acme.sh
  fi
  if [[ "$EMAIL" ]]; then
  ./acme.sh --install --days $RENEWDAYS --accountemail "$EMAIL"
  else
  ./acme.sh --install --days $RENEWDAYS
  fi
  if [ -f "${ACMECERTHOME}acme.sh.env" ]; then
    . "${ACMECERTHOME}acme.sh.env"
  fi
  "$ACMEBINARY" -v
  if [[ "$QUITEOUTPUT" != 'quite' ]]; then
    echo
    set_default_ca
    fix_acme_endpoint
    cecho "-----------------------------------------------------" $boldgreen
    echo "check acme auto renew cronjob setup: "
    cecho "-----------------------------------------------------" $boldgreen
    crontab -l | grep acme.sh
  else
    set_default_ca
    fix_acme_endpoint
  fi
  cecho "-----------------------------------------------------" $boldgreen
  echo "acme.sh updated"
  cecho "-----------------------------------------------------" $boldgreen
}

#####################
setup_acme() {
  # configure acme.sh defaults
  echo
}

#####################
check_acmeinstall() {
  # check if acme.sh is installed
  if [[ ! -d "${ACMECERTHOME}" || ! -f ${ACMECERTHOME}acme.sh.env ]]; then
    echo
    echo "acme.sh missing... installing acme.sh now..."
    install_acme
    echo
  fi
}

#####################
sslopts_check() {
  if [ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/crypto/chacha20poly1305/chacha20.c" ]; then
      # check /svr-setup/openssl-1.0.2f/crypto/chacha20poly1305/chacha20.c exists
      OPEENSSL_CFPATCHED='y'
  elif [ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/crypto/chacha/chacha_enc.c" ]; then
      # for openssl 1.1.0 native chacha20 support
      OPEENSSL_CFPATCHED='y'
  fi

  if [[ "$(nginx -V 2>&1 | grep LibreSSL | head -n1)" ]] || [[ "$OPEENSSL_CFPATCHED" = [yY] ]]; then
    if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/crypto/chacha20poly1305/chacha20.c" ]]; then
      CHACHACIPHERS='ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:'
    elif [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/crypto/chacha/chacha_enc.c" ]]; then
      CHACHACIPHERS='ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:'
    else
      CHACHACIPHERS='ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:'
    fi
  else
    CHACHACIPHERS=""
  fi

  DETECTOPENSSL_ONEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2)
  DETECTOPENSSL_ONEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-3 | grep -o 1.1.1)
  if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
      # openssl 1.1.0 unsupported flag enable-tlsext
      if [[ "$(grep -w 'tls1_3' "${DIR_TMP}/openssl-${OPENSSL_VERSION}/configdata.pm")" ]]; then
          TLSONETHREEOPT=' enable-tls1_3'
          TLSONETHREE_DETECT='y'
      else
          TLSONETHREEOPT=""
          TLSONETHREE_DETECT='n'
      fi
  fi

if [[ "$TLSONETHREE_DETECT" = [yY] ]]; then
  TLSONETHREE_CIPHERS='TLS13-AES-128-GCM-SHA256:TLS13-AES-256-GCM-SHA384:TLS13-CHACHA20-POLY1305-SHA256:TLS13-AES-128-CCM-8-SHA256:TLS13-AES-128-CCM-SHA256:'
else
  TLSONETHREE_CIPHERS=""
fi
  
  if [[ "$(nginx -V 2>&1 | grep -Eo 'with-http_v2_module')" = 'with-http_v2_module' ]] && [[ "$(nginx -V 2>&1 | grep -Eo 'with-http_spdy_module')" = 'with-http_spdy_module' ]]; then
    HTTPTWO=y
    LISTENOPT='ssl spdy http2'
    COMP_HEADER='spdy_headers_comp 5'
    SPDY_HEADER='add_header Alternate-Protocol  443:npn-spdy/3;'
    # removed in nginx 1.19.7+
    # http://hg.nginx.org/nginx/rev/827202ca1269
    # http://hg.nginx.org/nginx/rev/f790816a0e87
    #HTTPTWO_MAXFIELDSIZE='http2_max_field_size 16k;'
    #HTTPTWO_MAXHEADERSIZE='http2_max_header_size 32k;'
    #HTTPTWO_MAXREQUESTS='http2_max_requests 50000;'
  elif [[ "$(nginx -V 2>&1 | grep -Eo 'with-http_v2_module')" = 'with-http_v2_module' ]]; then
    HTTPTWO=y
    # check if backlogg directive is supported for listen 443 port - only needs to be added once globally for all nginx vhosts
    # CHECK_HTTPSBACKLOG=$(grep -rn listen /usr/local/nginx/conf/conf.d/ | grep -v '#' | grep 443 | grep ' ssl' | grep ' http2' | grep backlog | awk -F ':  ' '{print $2}' | grep -o backlog)
    # if [[ "$CHECK_HTTPSBACKLOG" != 'backlog' ]]; then
    #   if [[ ! -f /proc/user_beancounters ]]; then
    #       GETSOMAXCON_VALUE=$(sysctl net.core.somaxconn | awk -F  '= ' '{print $2}')
    #       SET_NGINXBACKLOG=$(($GETSOMAXCON_VALUE/16))
    #       ADD_BACKLOG=" backlog=$SET_NGINXBACKLOG"
    #   fi
    # fi
    if [[ "$(grep -rn listen /usr/local/nginx/conf/conf.d/*.conf | grep -v '#' | grep 443 | grep ' ssl' | grep -m1 -o reuseport )" != 'reuseport' ]]; then
      # check if reuseport is supported for listen 443 port - only needs to be added once globally for all nginx vhosts
      if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
        NGXVHOST_CHECKREUSEPORT=$(grep --color -Ro SO_REUSEPORT /usr/src/kernels | head -n1 | awk -F ":" '{print $2}')
      fi
      if [[ "$NGXVHOST_CHECKREUSEPORT" = 'SO_REUSEPORT' ]] || [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        ADD_REUSEPORT=' reuseport'
      else
        ADD_REUSEPORT=""
      fi
      LISTENOPT="ssl http2${ADD_REUSEPORT}${ADD_BACKLOG}"
    else
      LISTENOPT="ssl http2${ADD_BACKLOG}"
    fi
    COMP_HEADER='#spdy_headers_comp 5'
    SPDY_HEADER='#add_header Alternate-Protocol  443:npn-spdy/3;'
    # removed in nginx 1.19.7+
    # http://hg.nginx.org/nginx/rev/827202ca1269
    # http://hg.nginx.org/nginx/rev/f790816a0e87
    #HTTPTWO_MAXFIELDSIZE='http2_max_field_size 16k;'
    #HTTPTWO_MAXHEADERSIZE='http2_max_header_size 32k;'
    #HTTPTWO_MAXREQUESTS='http2_max_requests 50000;'
  else
    HTTPTWO=n
    LISTENOPT='ssl spdy'
    COMP_HEADER='spdy_headers_comp 5'
    SPDY_HEADER='add_header Alternate-Protocol  443:npn-spdy/3;'
  fi
}

# nginx 1.25.1+ deprecates the listen directive's http2 parameter. New HTTPS vhosts
# drop it from LISTENOPT and DEDI_LISTEN_HTTPS_V6 and get "http2 on;" ($HTTPTWO_ON)
# instead. Safe to call more than once. Same function in inc/nginx_configure.inc.
nginx_httptwo_directive() {
  if [[ "$(nginx -v 2>&1 | awk -F '/' '{print $2}' | awk '{print $1}' | awk -F '.' '{printf "%d%03d%03d\n", $1, $2, $3}')" -ge '1025001' ]]; then
    if [[ "$LISTENOPT" = *http2* ]]; then
      LISTENOPT="${LISTENOPT/ http2/}"
      HTTPTWO_ON='http2 on;'
    fi
    DEDI_LISTEN_HTTPS_V6="${DEDI_LISTEN_HTTPS_V6/ http2/}"
  else
    HTTPTWO_ON=''
  fi
}

#####################
detectcustom_webroot() {
  CUSTOM_WEBROOT=$1
  DETECT_VHOSTNAME=$2
  DETECTSSLVHOST_CONFIGFILENAME="${DETECT_VHOSTNAME}.ssl.conf"
  DETECTSSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${DETECTSSLVHOST_CONFIGFILENAME}"
if [ -f "$DETECTSSLVHOST_CONFIG" ]; then
  CURRENT_WEBROOT=$(awk '/root /{print $2}' /usr/local/nginx/conf/conf.d/${DETECT_VHOSTNAME}.ssl.conf | sed -e 's|;||')
fi
# ensure WEBROOTPATH only allocates CUSTOM_WEBROOT if detectcustom_webroot passes
# 2 values for $1 and $2 otherwise if only 1 value passed for $1 assume it's the vhostname
# when there is not custom web root path required.
if [[ "$CUSTOM_WEBROOT" && "$DETECT_VHOSTNAME" ]]; then
  WEBROOTPATH="$CUSTOM_WEBROOT"
elif [[ "$CUSTOM_WEBROOT" && -z "$DETECT_VHOSTNAME" ]]; then
  WEBROOTPATH="/home/nginx/domains/${CUSTOM_WEBROOT}/public"
fi
}

#####################
switch_httpsdefault() {
  echo
  echo "setting HTTPS default in /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"
  echo
  if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
echo "sed -i 's|^##x# HTTPS-DEFAULT|#x# HTTPS-DEFAULT|g' \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""
echo "sed -i \"s|#x# server {| server {|\" \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""
echo "sed -i \"s|#x#   $DEDI_LISTEN|   $DEDI_LISTEN|\" \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""
if [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V6" -eq '0' ]]; then
  echo "sed -i \"s|#x#   $DEDI_LISTEN_V6_ESCAPED|   $DEDI_LISTEN_V6|\" \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""
fi
echo "sed -i \"s|#x#   server_name ${vhostname} www.${vhostname};|   server_name ${vhostname} www.${vhostname};|\" \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""
echo "sed -i \"s|#x#   return 302 https://${vhostname}\$request_uri;|   return 302 https://${vhostname}\$request_uri;|\" \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""
echo "sed -i \"s|#x#   root /home/nginx/domains/${vhostname}/public;|   root /home/nginx/domains/${vhostname}/public;|\" \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""
echo "sed -i \"s|#x#   include \/usr\/local\/nginx\/conf\/staticfiles.conf;|   include \/usr\/local\/nginx\/conf\/staticfiles.conf;|\" \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""
echo "sed -i \"s|#x# }| }|\" \"/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf\""

# all edits in one sed run, so the vhost is switched in one step or not at all
switchdefault_v6=()
if [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V6" -eq '0' ]]; then
  switchdefault_v6=(-e "s|#x#   $DEDI_LISTEN_V6_ESCAPED|   $DEDI_LISTEN_V6|")
fi
if ! sed -i -e 's|^##x# HTTPS-DEFAULT|#x# HTTPS-DEFAULT|g' \
  -e "s|#x# server {| server {|" \
  -e "s|#x#   $DEDI_LISTEN|   $DEDI_LISTEN|" \
  "${switchdefault_v6[@]}" \
  -e "s|#x#   server_name ${vhostname} www.${vhostname};|   server_name ${vhostname} www.${vhostname};|" \
  -e "s|#x#   return 302 https:\/\/${vhostname}\$request_uri;|   return 302 https:\/\/${vhostname}\$request_uri;|" \
  -e "s|#x#   root /home/nginx/domains/${vhostname}/public;|   root /home/nginx/domains/${vhostname}/public;|" \
  -e "s|#x#   include \/usr\/local\/nginx\/conf\/staticfiles.conf;|   include \/usr\/local\/nginx\/conf\/staticfiles.conf;|" \
  -e "s|#x# }| }|" \
  -e '/^# Centmin Mod Getting Started Guide/d' \
  -e '/^# must read https:\/\/centminmod.com\/getstarted.html/d' \
  -e '/^# For HTTP\/2 SSL Setup/d' \
  -e '/^# read https:\/\/centminmod.com\/nginx_configure_https_ssl_spdy.html/d' \
  -e '/^# read https:\/\/centminmod.com\/letsencrypt-freessl.html/d' \
  -e '/^# redirect from www to non-www  forced SSL/d' \
  -e '/^# uncomment, save file and restart Nginx to enable/d' \
  -e '/^# if unsure use return 302 before using return 301/d' \
  -e '/^# server {/d' \
  -e "/^#   server_name ${vhostname} www.${vhostname};/d" \
  -e '/^#    return 302 https:\/\/$server_name$request_uri;/d' \
  -e '/^# }/d' \
  -e '/^#       listen   80;/d' \
  -e '/#       listen   \[::\]:80;/d' \
  -e "/^#       server_name ${vhostname} www.${vhostname};/d" \
  -e '/^#       return 302 https:\/\/$server_name$request_uri;/d' \
  "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"; then
  echo "failed: could not update /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf, it is unchanged"
  return 1
fi

  echo
  echo "remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
  rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
  echo
  fi
}

#####################
gen_selfsigned() {
  # create what is missing of the site's self-signed key and certificate pair and dhparam.pem
  local gs_dir="/usr/local/nginx/conf/ssl/$1" gs_left='' gs_gone='' gs_pair='n' gs_name
  vhostname="$1"
  if [ ! -f /usr/local/nginx/conf/ssl ]; then
    mkdir -p /usr/local/nginx/conf/ssl
  fi
  
  if [ ! -d /usr/local/nginx/conf/ssl/${vhostname} ]; then
    mkdir -p /usr/local/nginx/conf/ssl/${vhostname}
  fi

  # cloudflare authenticated origin pull cert
  # setup https://community.centminmod.com/threads/13847/
  if [ ! -d /usr/local/nginx/conf/ssl/cloudflare/${vhostname} ]; then
    mkdir -p /usr/local/nginx/conf/ssl/cloudflare/${vhostname}
    /usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh fetch "$CLOUDFLARE_AUTHORIGINPULLCERT" /usr/local/nginx/conf/ssl/cloudflare/${vhostname}/origin.crt
  fi

  if [ ! -f /usr/local/nginx/conf/ssl_include.conf ]; then
cat > "/usr/local/nginx/conf/ssl_include.conf"<<EVS
ssl_session_cache      shared:SSL:10m;
ssl_session_timeout    60m;
ssl_protocols  TLSv1 TLSv1.1 TLSv1.2;  
EVS
  fi

  if [[ ! -f "${gs_dir}/${vhostname}.key" ]]; then
    gs_pair='y'; gs_gone='key'; gs_left='crt'
  fi
  if [[ ! -f "${gs_dir}/${vhostname}.crt" ]]; then
    gs_pair='y'; gs_gone='crt'; gs_left='key'
  fi
  if [[ "$gs_pair" = 'y' && -f "${gs_dir}/${vhostname}.${gs_left}" ]]; then
    gs_name="^[^#]*/${vhostname//./\\.}\\."
    if grep -qs "${gs_name}${gs_left};" "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" "${gs_dir}/${vhostname}.crt.key.conf" &&
      ! grep -qs "${gs_name}${gs_gone};" "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" "${gs_dir}/${vhostname}.crt.key.conf"; then
      # nginx uses it with a file from elsewhere, i.e. a paid certificate: leave it alone
      gs_pair='n'
    elif cp -a "${gs_dir}/${vhostname}.${gs_left}" "${gs_dir}/${vhostname}.${gs_left}-${DT}.bak"; then
      echo "${vhostname}.${gs_gone} is missing, so a new self-signed pair replaces ${gs_dir}/${vhostname}.${gs_left}"
      echo "the previous file is kept in ${gs_dir}/${vhostname}.${gs_left}-${DT}.bak"
    else
      echo "failed: could not copy ${gs_dir}/${vhostname}.${gs_left} aside, it is unchanged"
      return 1
    fi
  fi

  pushd /usr/local/nginx/conf/ssl/${vhostname}
  
  if [[ "$gs_pair" = 'y' ]]; then
  cecho "---------------------------------------------------------------" $boldyellow
  cecho "Generating self signed SSL certificate..." $boldgreen
  cecho "CSR file can also be used to be submitted for paid SSL certificates" $boldgreen
  cecho "If using for paid SSL certificates be sure to keep both private key and CSR safe" $boldgreen
  cecho "creating CSR File: ${vhostname}.csr" $boldgreen
  cecho "creating private key: ${vhostname}.key" $boldgreen
  cecho "creating self-signed SSL certificate: ${vhostname}.crt" $boldgreen
  sleep 9
  
  if [[ -z "$SELFSIGNEDSSL_O" ]]; then
    SELFSIGNEDSSL_O="$vhostname"
  else
    SELFSIGNEDSSL_O="$SELFSIGNEDSSL_O"
  fi
  
  if [[ -z "$SELFSIGNEDSSL_OU" ]]; then
    SELFSIGNEDSSL_OU="$vhostname"
  else
    SELFSIGNEDSSL_OU="$SELFSIGNEDSSL_OU"
  fi
  
  echo "openssl req -new -newkey rsa:2048 -sha256 -nodes -out ${vhostname}.csr -keyout ${vhostname}.key -subj \"/C=${SELFSIGNEDSSL_C}/ST=${SELFSIGNEDSSL_ST}/L=${SELFSIGNEDSSL_L}/O=${SELFSIGNEDSSL_O}/OU=${SELFSIGNEDSSL_OU}/CN=${vhostname}\""
  openssl req -new -newkey rsa:2048 -sha256 -nodes -out ${vhostname}.csr -keyout ${vhostname}.key -subj "/C=${SELFSIGNEDSSL_C}/ST=${SELFSIGNEDSSL_ST}/L=${SELFSIGNEDSSL_L}/O=${SELFSIGNEDSSL_O}/OU=${SELFSIGNEDSSL_OU}/CN=${vhostname}"
  echo "openssl x509 -req -days 36500 -sha256 -in ${vhostname}.csr -signkey ${vhostname}.key -out ${vhostname}.crt"
  openssl x509 -req -days 36500 -sha256 -in ${vhostname}.csr -signkey ${vhostname}.key -out ${vhostname}.crt
  fi
  
  if [ ! -f dhparam.pem ]; then
  echo
  cecho "---------------------------------------------------------------" $boldyellow
  cecho "Generating dhparam.pem file - can take a few minutes..." $boldgreen
  
  dhparamstarttime=$(TZ=UTC date +%s.%N)
  
  openssl dhparam -out dhparam.pem 2048
  
  dhparamendtime=$(TZ=UTC date +%s.%N)
  DHPARAMTIME=$(echo "$dhparamendtime-$dhparamstarttime"|bc)
  cecho "dhparam file generation time: $DHPARAMTIME" $boldyellow
  fi
  popd
  return 0
}

#####################
sslvhostsetup_mainhostname() {
  vhostname="$1"

  if [[ ! -f "${MAIN_HOSTNAMEVHOSTSSLFILE}" && ! -d "/home/nginx/domains/${vhostname}/public" ]]; then
  echo
  echo "create ${MAIN_HOSTNAMEVHOSTSSLFILE}"
  echo

# Support secondary dedicated IP configuration for centmin mod
# nginx vhost generator, so out of the box, new nginx vhosts 
# generated will use the defined SECOND_IP=111.222.333.444 where
# the IP is a secondary IP addressed added to the server.
# You define SECOND_IP variable is centmin mod persistent config
# file outlined at https://centminmod.com/upgrade.html#persistent
# you manually creat the file at /etc/centminmod/custom_config.inc
# and add SECOND_IP=yoursecondary_IPaddress variable to it which
# will be registered with nginx vhost generator routine so that 
# any new nginx vhosts created via centmin.sh menu option 2 or
# /usr/bin/nv or centmin.sh menu option 22, will have pre-defined
# SECOND_IP ip address set in the nginx vhost's listen directive
#
# also check if system can resolve to a public IPv6 address to determine
# if nginx vhost should support IPv6 listen directive
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo
  echo "VPS_IPSIX_CHECK_DISABLE=$VPS_IPSIX_CHECK_DISABLE"
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] ]]; then
  IP_SYSTEM_CHECK_V4=$(curl -4s${CURL_TIMEOUTS} -A "${CURL_AGENT} Nginx Vhost Listener IPv4 CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
  IP_SYSTEM_CHECK_V6=$(curl -6s${CURL_TIMEOUTS} -A "${CURL_AGENT} Nginx Vhost Listener IPv6 CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
  if [ ! -f /usr/bin/ipcalc ]; then
    yum -q -y install ipcalc
    IP_SYSTEM_VALIDATE_V4=$(/usr/bin/ipcalc -s4c "$IP_SYSTEM_CHECK_V4" >/dev/null 2>&1; echo $?)
    IP_SYSTEM_VALIDATE_V6=$(/usr/bin/ipcalc -s6c "$IP_SYSTEM_CHECK_V6" >/dev/null 2>&1; echo $?)
  elif [ -f /usr/bin/ipcalc ]; then
    IP_SYSTEM_VALIDATE_V4=$(/usr/bin/ipcalc -s4c "$IP_SYSTEM_CHECK_V4" >/dev/null 2>&1; echo $?)
    IP_SYSTEM_VALIDATE_V6=$(/usr/bin/ipcalc -s6c "$IP_SYSTEM_CHECK_V6" >/dev/null 2>&1; echo $?)
  fi
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo "IP_SYSTEM_VALIDATE_V4=$IP_SYSTEM_VALIDATE_V4"
  echo "IP_SYSTEM_VALIDATE_V6=$IP_SYSTEM_VALIDATE_V6"
fi
if [[ -z "$SECOND_IP" ]]; then
  DEDI_IP=""
  # if VPS_IPSIX_CHECK_DISABLE=y then set default ipv4 listener
  # if VPS_IPSIX_CHECK_DISABLE != y then set listeners based on
  # IP_SYSTEM_VALIDATE_V4 and IP_SYSTEM_VALIDATE_V6 values where
  # 0 = valid and 1 = not valid
  if [[ "$VPS_IPSIX_CHECK_DISABLE" = [yY] ]]; then
    DEDI_LISTEN="listen   80;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V4" -eq '0' ]]; then
    DEDI_LISTEN="listen   80;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V4" -ne '0' ]]; then
    DEDI_LISTEN=""
  fi
  if [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V6" -eq '0' ]]; then
    DEDI_LISTEN_V6="listen   [::]:80;"
    DEDI_LISTEN_V6_ESCAPED=$(echo "$DEDI_LISTEN_V6" | sed 's/\[/\\[/g; s/\]/\\]/g')
    DEDI_LISTEN_HTTPS_V6="listen   [::]:443 ssl http2;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V6" -ne '0' ]]; then
    DEDI_LISTEN_V6=""
    DEDI_LISTEN_V6_ESCAPED=""
  else
    DEDI_LISTEN_V6=""
    DEDI_LISTEN_V6_ESCAPED=""
  fi
elif [[ "$SECOND_IP" ]]; then
  DEDI_IP=$(echo $(echo ${SECOND_IP}:))
  DEDI_LISTEN="listen   ${DEDI_IP}80;"
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo "DEDI_LISTEN=$DEDI_LISTEN"
  echo "DEDI_LISTEN_V6=$DEDI_LISTEN_V6"
fi

if [ ! -f /usr/local/nginx/conf/ssl ]; then
  mkdir -p /usr/local/nginx/conf/ssl
fi

if [ ! -d /usr/local/nginx/conf/ssl/${vhostname} ]; then
  mkdir -p /usr/local/nginx/conf/ssl/${vhostname}
fi

# cloudflare authenticated origin pull cert
# setup https://community.centminmod.com/threads/13847/
if [ ! -d /usr/local/nginx/conf/ssl/cloudflare/${vhostname} ]; then
  mkdir -p /usr/local/nginx/conf/ssl/cloudflare/${vhostname}
  /usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh fetch "$CLOUDFLARE_AUTHORIGINPULLCERT" /usr/local/nginx/conf/ssl/cloudflare/${vhostname}/origin.crt
elif [ -d /usr/local/nginx/conf/ssl/cloudflare/${vhostname} ]; then
  /usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh fetch "$CLOUDFLARE_AUTHORIGINPULLCERT" /usr/local/nginx/conf/ssl/cloudflare/${vhostname}/origin.crt
fi

if [ ! -f /usr/local/nginx/conf/ssl_include.conf ]; then
cat > "/usr/local/nginx/conf/ssl_include.conf"<<EVS
ssl_session_cache      shared:SSL:10m;
ssl_session_timeout    60m;
ssl_protocols  TLSv1 TLSv1.1 TLSv1.2;  
EVS
fi

if [ ! -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
cat > "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf"<<EVT
  ssl_dhparam /usr/local/nginx/conf/ssl/${vhostname}/dhparam.pem;
  ssl_certificate      /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt;
  ssl_certificate_key  /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key;
  #ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-trusted.crt;
EVT
fi

cd /usr/local/nginx/conf/ssl/${vhostname}

cecho "---------------------------------------------------------------" $boldyellow
cecho "Generating self signed SSL certificate..." $boldgreen
cecho "CSR file can also be used to be submitted for paid SSL certificates" $boldgreen
cecho "If using for paid SSL certificates be sure to keep both private key and CSR safe" $boldgreen
cecho "creating CSR File: ${vhostname}.csr" $boldgreen
cecho "creating private key: ${vhostname}.key" $boldgreen
cecho "creating self-signed SSL certificate: ${vhostname}.crt" $boldgreen
sleep 9

if [[ -z "$SELFSIGNEDSSL_O" ]]; then
  SELFSIGNEDSSL_O="$vhostname"
else
  SELFSIGNEDSSL_O="$SELFSIGNEDSSL_O"
fi

if [[ -z "$SELFSIGNEDSSL_OU" ]]; then
  SELFSIGNEDSSL_OU="$vhostname"
else
  SELFSIGNEDSSL_OU="$SELFSIGNEDSSL_OU"
fi

if [[ "$SELFSIGNEDSSL_ECDSA" = [yY] ]]; then
  # self-signed ssl cert with SANs for ECDSA
cat > /tmp/reqecc.cnf <<EOF
[req]
default_bits       = 2048
distinguished_name = req_distinguished_name
req_extensions     = v3_req
prompt = no
[req_distinguished_name]
C = ${SELFSIGNEDSSL_C}
ST = ${SELFSIGNEDSSL_ST}
L = ${SELFSIGNEDSSL_L}
O = ${vhostname}
OU = ${vhostname}
CN = ${vhostname}
[v3_req]
keyUsage = digitalSignature
extendedKeyUsage = serverAuth
subjectAltName = @alt_names
[alt_names]
DNS.1 = ${vhostname}
DNS.2 = www.${vhostname}
EOF

cat > /tmp/v3extecc.cnf <<EOF
authorityKeyIdentifier=keyid,issuer
basicConstraints=CA:FALSE
keyUsage = digitalSignature, nonRepudiation
subjectAltName = @alt_names

[alt_names]
DNS.1 = ${vhostname}
DNS.2 = www.${vhostname}
EOF

  openssl ecparam -out ${vhostname}.key -name prime256v1 -genkey
  openssl req -new -sha256 -key ${vhostname}.key -nodes -out ${vhostname}.csr -config /tmp/reqecc.cnf
  openssl x509 -req -days 36500 -sha256 -in ${vhostname}.csr -signkey ${vhostname}.key -out ${vhostname}.crt -extfile /tmp/v3extecc.cnf
  openssl x509 -noout -text < ${vhostname}.crt

  rm -f /tmp/reqecc.cnf
  rm -f /tmp/v3extecc.cnf
else
  # self-signed ssl cert with SANs
cat > /tmp/req.cnf <<EOF
[req]
default_bits       = 2048
distinguished_name = req_distinguished_name
req_extensions     = v3_req
prompt = no
[req_distinguished_name]
C = ${SELFSIGNEDSSL_C}
ST = ${SELFSIGNEDSSL_ST}
L = ${SELFSIGNEDSSL_L}
O = ${vhostname}
OU = ${vhostname}
CN = ${vhostname}
[v3_req]
keyUsage = keyEncipherment, dataEncipherment
extendedKeyUsage = serverAuth
subjectAltName = @alt_names
[alt_names]
DNS.1 = ${vhostname}
DNS.2 = www.${vhostname}
EOF

cat > /tmp/v3ext.cnf <<EOF
authorityKeyIdentifier=keyid,issuer
basicConstraints=CA:FALSE
keyUsage = digitalSignature, nonRepudiation, keyEncipherment, dataEncipherment
subjectAltName = @alt_names

[alt_names]
DNS.1 = ${vhostname}
DNS.2 = www.${vhostname}
EOF
  echo
  cat /tmp/req.cnf
  echo
  cat /tmp/v3ext.cnf
  echo
  openssl req -new -newkey rsa:2048 -sha256 -nodes -out ${vhostname}.csr -keyout ${vhostname}.key -config /tmp/req.cnf
  # openssl req -new -newkey rsa:2048 -sha256 -nodes -out ${vhostname}.csr -keyout ${vhostname}.key -subj "/C=${SELFSIGNEDSSL_C}/ST=${SELFSIGNEDSSL_ST}/L=${SELFSIGNEDSSL_L}/O=${vhostname}/OU=${vhostname}/CN=${vhostname}"
  openssl req -noout -text -in ${vhostname}.csr | grep DNS
  openssl x509 -req -days 36500 -sha256 -in ${vhostname}.csr -signkey ${vhostname}.key -out ${vhostname}.crt -extfile /tmp/v3ext.cnf
  # openssl req -x509 -nodes -days 36500 -sha256 -newkey rsa:2048 -keyout ${vhostname}.key -out ${vhostname}.crt -config /tmp/req.cnf
  
  rm -f /tmp/req.cnf
  rm -f /tmp/v3ext.cnf
fi

echo
cecho "---------------------------------------------------------------" $boldyellow
cecho "Generating dhparam.pem file - can take a few minutes..." $boldgreen

dhparamstarttime=$(TZ=UTC date +%s.%N)

openssl dhparam -out dhparam.pem 2048

dhparamendtime=$(TZ=UTC date +%s.%N)
DHPARAMTIME=$(echo "$dhparamendtime-$dhparamstarttime"|bc)
cecho "dhparam file generation time: $DHPARAMTIME" $boldyellow

# main hostname's ssl vhost at virual.ssl.conf
nginx_httptwo_directive
cat > "${MAIN_HOSTNAMEVHOSTSSLFILE}"<<ESS
# Centmin Mod Getting Started Guide
# must read https://centminmod.com/getstarted.html
# For HTTP/2 SSL Setup
# read https://centminmod.com/nginx_configure_https_ssl_HTTP/2.html

# redirect from www to non-www  forced SSL
# uncomment, save file and restart Nginx to enable
# if unsure use return 302 before using return 301
# server {
#       listen   ${DEDI_IP}80;
#       $DEDI_LISTEN_V6
#       server_name ${vhostname} www.${vhostname};
#       return 302 https://\${vhostname}\$request_uri;
# }

server {
  listen ${DEDI_IP}443 default_server $LISTENOPT;
  $HTTPTWO_ON
  server_name $vhostname;

  include /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf;
  include /usr/local/nginx/conf/ssl_include.conf;

  $CFAUTHORIGINPULL_INCLUDES
  $HTTPTWO_MAXFIELDSIZE
  $HTTPTWO_MAXHEADERSIZE
  $HTTPTWO_MAXREQUESTS
  # mozilla recommended
  ssl_ciphers ${TLSONETHREE_CIPHERS}ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:DHE-RSA-AES128-GCM-SHA256:DHE-RSA-AES256-GCM-SHA384;
  ssl_prefer_server_ciphers   on;
  $SPDY_HEADER
  
  # before enabling HSTS line below read centminmod.com/nginx_domain_dns_setup.html#hsts
  #add_header Strict-Transport-Security "max-age=31536000; includeSubdomains;";
  #add_header X-Frame-Options SAMEORIGIN;
  add_header X-Xss-Protection "1; mode=block" always;
  add_header X-Content-Type-Options "nosniff" always;
  #add_header Referrer-Policy "strict-origin-when-cross-origin";
  #add_header Permissions-Policy "accelerometer=(), camera=(), geolocation=(), gyroscope=(), magnetometer=(), microphone=(), payment=(), usb=()";
  $COMP_HEADER;
  ssl_buffer_size 16k;
  ssl_session_tickets on;
  
  # enable ocsp stapling
  #resolver 8.8.8.8 8.8.4.4 1.1.1.1 1.0.0.1 valid=10m;
  #resolver_timeout 10s;
  #ssl_stapling off;
  #ssl_stapling_verify off;

# ngx_pagespeed & ngx_pagespeed handler
#include /usr/local/nginx/conf/pagespeed.conf;
#include /usr/local/nginx/conf/pagespeedhandler.conf;
#include /usr/local/nginx/conf/pagespeedstatslog.conf;

# limit_conn limit_per_ip 16;
# ssi  on;

        location /nginx_status {
        stub_status on;
        access_log   off;
        allow 127.0.0.1;
        #allow youripaddress;
        deny all;
        }

  access_log              /var/log/nginx/localhost.access.ssl.log     main buffer=256k flush=5m;
  error_log               /var/log/nginx/localhost.error.ssl.log      error;

  #include /usr/local/nginx/conf/autoprotect/$vhostname/autoprotect-$vhostname.conf;
  root   html;
  # uncomment cloudflare.conf include if using cloudflare for
  # server and/or vhost site
  #include /usr/local/nginx/conf/cloudflare.conf;

  location / {
    # block common exploits, sql injections etc
    #include /usr/local/nginx/conf/block.conf;
    
    #Enables directory listings when index file not found
    #autoindex  on;
    
    #Shows file listing times as local time
    #autoindex_localtime on;
    
    # Wordpress Permalinks example
    #try_files \$uri \$uri/ /index.php?q=\$uri&\$args;
  }

  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  include /usr/local/nginx/conf/include_opcache.conf;
  #include /usr/local/nginx/conf/phpstatus.conf;
  include /usr/local/nginx/conf/drop.conf;
  #include /usr/local/nginx/conf/errorpage.conf;
  include /usr/local/nginx/conf/vts_mainserver.conf;
}
ESS

  if [ -f /usr/bin/ngxreload ]; then
    /usr/bin/ngxreload
  fi
else
  echo
  if [ -f "${MAIN_HOSTNAMEVHOSTSSLFILE}" ]; then
    echo "${MAIN_HOSTNAMEVHOSTSSLFILE} already exists"
  fi
  if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
    echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
  fi
  echo
fi # "${MAIN_HOSTNAMEVHOSTSSLFILE}" doesn't exist
}

#####################
acme_replace_file() {
  # acme_replace_file FILE COMMAND [ARGS]: replace FILE with the output of COMMAND
  # in one step. When COMMAND or a write fails, i.e. a full disk, FILE is unchanged
  local target tmp
  if ! target=$(readlink -f "$1") || ! tmp=$(mktemp "${target}.XXXXXX"); then
    echo "failed: could not write $1, it is unchanged"
    return 1
  fi
  shift
  if "$@" > "$tmp" && [ -s "$tmp" ]; then
    if [ -f "$target" ]; then
      chmod --reference="$target" "$tmp" && chown --reference="$target" "$tmp"
    else
      chmod 0644 "$tmp"
    fi && mv -f "$tmp" "$target" && return 0
  fi
  rm -f "$tmp"
  echo "failed: could not write $target, it is unchanged"
  return 1
}

#####################
acme_vhost_backup() {
  # back up the site's nginx vhosts and SSL include before an order edits them
  local src dst
  # set by this order for acme_crtkeyinc_switch, not left over from a previous one
  CRTKEYINC_TRUSTED=''
  for src in "$SSLVHOST_CONFIG" "/usr/local/nginx/conf/conf.d/${vhostname}.conf" "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf"; do
    [ -f "$src" ] || continue
    dst="${ACMEBACKUPDIR}/${src##*/}-acmebackup-${DT}"
    if ! cp -aL "$src" "$dst" || ! cmp -s "$src" "$dst"; then
      echo "failed: could not back up $src to $dst, nothing was changed"
      return 1
    fi
  done
}

#####################
acme_vhost_awk() {
  # acme_vhost_awk include|vhost|names|root FILE: read an nginx vhost file by server block.
  # include prints the site's inline ssl_certificate, ssl_certificate_key,
  #   ssl_trusted_certificate and ssl_dhparam lines
  # vhost prints FILE with those lines replaced by the ${vhostname}.crt.key.conf include
  # names prints FILE with server_name set to $DOMAIN_LISTNGX in the site's own server
  #   blocks and in the commented server_name lines of the stock vhosts
  # root prints FILE with the server level root of those blocks, every root in them with
  #   the same value and the commented root lines set to $WEBROOTPATH. A block without a
  #   server level root has the site's default folder as that value
  # exits 3 when there are no inline lines to move, no server block for the site or no
  # such root in one, and 4 when it can not tell which lines are the site's
  LC_ALL=C NEWROOT="$WEBROOTPATH" awk -v mode="$1" -v site="$vhostname" -v newnames="$DOMAIN_LISTNGX" \
    -v inc="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" '
  function serves(held, name,   part, n, i, w, r, most) {
    # how well a server_name list serves name, as Nginx ranks it: 1000 for the name itself,
    # then the longest *.name or .name, then the longest name.*, and 0 for none
    n = split(tolower(held), part, " ")
    name = tolower(name)
    most = 0
    for (i = 1; i <= n; i++) {
      w = part[i]
      r = 0
      if (w == name || w == "." name) r = 1000
      else if (w ~ /^[*]?[.]/) {
        sub(/^[*]/, "", w)
        if (length(name) > length(w) && substr(name, length(name) - length(w) + 1) == w) r = 300 + length(w)
      } else if (w ~ /[.][*]$/ && index(name, substr(w, 1, length(w) - 1)) == 1) r = length(w)
      if (r > most) most = r
    }
    return most
  }
  function hide(text) { gsub(/./, "_", text); return text }
  # the folder of the site in block i
  function home(i) { return sn_first[i] ? sn_value[sn_first[i]] : "/home/nginx/domains/" site "/public" }
  function put(i, from, to, text) {
    # replace columns from-to of line i, and drop the line when nothing is left on it
    line[i] = substr(line[i], 1, from - 1) text substr(line[i], to + 1)
    if (line[i] ~ /^[ \t\r]*$/) drop[i] = 1
  }
  function directive() {
    if (b && depth == 1) {
      if (cmd ~ /^ssl_(certificate|certificate_key|trusted_certificate|dhparam)$/) {
        if (start != NR || midway) bad[b] = 1
        active[NR] = b
        lines[b] = lines[b] "\n" cmd args
        if (cmd == "ssl_certificate") tls[b] = cert[b] = 1
        if (!pos[b] || (cmd == "ssl_dhparam" && !dhparam[b])) pos[b] = NR
        if (cmd == "ssl_dhparam") dhparam[b] = 1
      } else {
        other = 1
        if (cmd == "server_name") names[b] = names[b] args
        if (cmd == "listen" && args ~ / (ssl|quic)( |$)/) tls[b] = 1
        if (cmd == "include" && args == " " inc) used = tls[b] = done[b] = 1
      }
    }
    if (b && (mode == "root" ? cmd == "root" : cmd == "server_name" && depth == 1)) {
      # where the directive is, and the folder of a root as Nginx reads it
      sn_block[++sn] = b
      sn_line[sn] = start
      sn_from[sn] = startcol
      sn_end[sn] = NR
      sn_to[sn] = col
      if (first ~ /^["\047].*["\047]$/) first = substr(first, 2, length(first) - 2)
      sub(/\/$/, "", first)
      sn_value[sn] = first
      if (depth == 1 && !sn_first[b]) sn_first[b] = sn
    }
    cmd = args = ""
  }
  {
    line[NR] = s = $0
    sub(/\r$/, "", s)
    at[NR] = b
    midway = (cmd != "")
    other = brace = 0
    if (b && depth == 1 && !midway && s ~ /^[ \t]*#+[ \t]*ssl_(certificate|certificate_key|trusted_certificate|dhparam)[ \t]+[^ \t;]+[ \t]*;/) note[NR] = b
    # hide escapes, ${variables} and what quotes hide from nginx, in place so that the
    # columns stay right (\001 stands for a quote), and drop comments
    gsub(/\\./, "__", s)
    while (match(s, /\$\{[^}]*\}/)) s = substr(s, 1, RSTART - 1) hide(substr(s, RSTART, RLENGTH)) substr(s, RSTART + RLENGTH)
    while (match(s, /"[^"]*"|\047[^\047]*\047/)) {
      q = substr(s, RSTART + 1, RLENGTH - 2)
      if (lua) q = hide(q)
      gsub(/[][{}()#;"\047 \t]/, "_", q)
      s = substr(s, 1, RSTART - 1) "\001" q "\001" substr(s, RSTART + RLENGTH)
    }
    if (lua) sub(/--.*/, "", s)
    else if (match(s, /(^|[ \t;{}])#/)) s = substr(s, 1, RSTART + RLENGTH - 2)
    sub(/[ \t]+$/, "", s)
    code[NR] = length(s)
    col = 0
    while (match(s, /[{};]|[^ \t{};]+/)) {
      w = substr(s, RSTART, RLENGTH)
      s = substr(s, RSTART + RLENGTH)
      wordcol = col + RSTART
      col = wordcol + RLENGTH - 1
      gsub(/\001/, "", w)
      if (w == "") continue
      if (lua) {
        if (w == "{") lua++
        if (w == "}" && !--lua) cmd = args = ""
      } else if (w == "{") {
        brace = 1
        if (cmd ~ /_by_lua_block$/) { lua = 1; continue }
        if (!depth++ && cmd == "server") at[NR] = b = ++blocks
        cmd = args = ""
      } else if (w == "}") {
        brace = 1
        if (!--depth) b = 0
        cmd = args = ""
      } else if (w == ";") directive()
      else if (cmd == "") { cmd = w; start = NR; startcol = wordcol }
      else {
        if (args == "") first = substr(line[NR], wordcol, col - wordcol + 1)
        args = args " " w
      }
    }
    if (NR in active) {
      if (cmd != "" || brace) bad[active[NR]] = 1
      if (other) shared[active[NR]] = 1
    }
  }
  END {
    if (mode == "names" || mode == "root") {
      # own blocks: the ones Nginx gives the site to, among the TLS blocks and among the
      # others, or the www.<site> ones when no block of that kind serves the site
      for (i = 1; i <= blocks; i++) {
        tls[i] += 0
        rank[i] = serves(names[i], site)
        rank[i] = rank[i] ? 1000 + rank[i] : serves(names[i], "www." site)
        if (rank[i] > best[tls[i]]) best[tls[i]] = rank[i]
      }
      if (depth || lua || !(best[0] + best[1])) exit 3
      wanted = split(newnames, want, " ")
      text = mode == "root" ? "root " ENVIRON["NEWROOT"] ";" : "server_name " newnames ";"
      note_re = "^[ \t]*#[#x \t]*" (mode == "root" ? "root[ \t]+[^ \t;]+[ \t]*;" : "server_name[ \t][^;]*;")
      for (i = 1; i <= blocks; i++) {
        if (!rank[i] || rank[i] != best[tls[i]]) continue
        if (mode == "root") {
          list[i] = text
          for (k = 1; k <= sn; k++) if (sn_block[k] == i && sn_value[k] == home(i)) rooted = 1
          continue
        }
        # a wildcard of the block that serves the site stays: other names depend on it
        keep = list[i] = ""
        n = split(names[i], word, " ")
        for (j = 1; j <= n; j++) if (word[j] ~ /^[*.]|[*]$/ && (serves(word[j], site) || serves(word[j], "www." site))) keep = keep " " word[j]
        for (j = 1; j <= wanted; j++) {
          # leave out a name its wildcard covers, unless it is listed beside it, and one
          # that another block of the same kind has
          taken = serves(keep, want[j]) && !index(tolower(names[i]) " ", " " tolower(want[j]) " ")
          for (k = 1; k <= blocks; k++) if (tls[k] == tls[i] && rank[k] != rank[i] && serves(names[k], want[j]) == 1000) taken = 1
          if (!taken) list[i] = list[i] " " want[j]
        }
        # the first name is $server_name
        list[i] = "server_name" (serves(list[i], site) ? list[i] keep : keep list[i]) ";"
      }
      if (mode == "root" && !rooted) exit 3
      for (i = 1; i <= NR; i++) if (!code[i] && (!at[i] || at[i] in list) && line[i] ~ note_re) {
        put(i, index(line[i], mode == "root" ? "root" : "server_name"), index(line[i], ";"), at[i] ? list[at[i]] : text)
      }
      # from the last one, so that the columns of the others stay right
      for (k = sn; k; k--) if (sn_block[k] in list) {
        # a root inside the block follows the site only from the same folder
        j = sn_first[sn_block[k]]
        if (mode == "root" && sn_value[k] != home(sn_block[k])) continue
        for (i = sn_line[k] + 1; i <= sn_end[k]; i++) if (code[i]) {
          match(line[i], /^[ \t]*/)
          put(i, RLENGTH + 1, i == sn_end[k] ? sn_to[k] : code[i], "")
        }
        put(sn_line[k], sn_from[k], sn_line[k] == sn_end[k] ? sn_to[k] : code[sn_line[k]], mode == "root" || k == j ? list[sn_block[k]] : "")
      }
      for (i = 1; i <= NR; i++) if (!drop[i]) print line[i]
      exit 0
    }
    for (i = 1; i <= blocks; i++) if (cert[i]) {
      count++
      last = i
      r = serves(names[i], site)
      if (r > top) { top = r; own = i }
    }
    if (!count || (!own && used)) exit 3
    if (!own && count == 1) own = last
    if (!own) exit 4
    if (done[own]) exit 3
    if (bad[own] || depth || lua) exit 4
    # another TLS block with the same certificate lines uses the same include
    for (i = 1; i <= blocks; i++) move[i] = (i == own || (cert[i] && lines[i] == lines[own] && !bad[i] && !done[i] && !shared[i] && !shared[own]))
    for (i = 1; i <= NR; i++) {
      if (mode == "include") {
        if (active[i] == own || note[i] == own) print line[i]
      } else if (move[active[i]]) {
        if (pos[active[i]] == i) print "  include " inc ";"
      } else if (note[i] != own) print line[i]
    }
  }' "$2"
}

#####################
acme_vhost_names() {
  # acme_vhost_names [FILE]: set server_name in FILE, by default the site's HTTPS vhost
  local avn_file="${1:-$SSLVHOST_CONFIG}"
  acme_vhost_awk names "$avn_file" > /dev/null
  case $? in
    0) acme_vhost_awk names "$avn_file" 2>/dev/null | cmp -s - "$avn_file" || acme_replace_file "$avn_file" acme_vhost_awk names "$avn_file" ;;
    3) echo "no server_name in $avn_file is for $vhostname: its server_name lines are unchanged" ;;
    *)
      echo "failed: could not read $avn_file, it is unchanged"
      return 1
      ;;
  esac
}

#####################
acme_vhost_root() {
  # acme_vhost_root FILE: point the site's web root in FILE at $WEBROOTPATH
  acme_vhost_awk root "$1" > /dev/null
  case $? in
    0) acme_vhost_awk root "$1" 2>/dev/null | cmp -s - "$1" || acme_replace_file "$1" acme_vhost_awk root "$1" || return 1 ;;
    3) echo "$1 has no web root of $vhostname to change: its root lines are unchanged" ;;
    *)
      echo "failed: could not read $1, it is unchanged"
      return 1
      ;;
  esac
  grep 'root ' "$1"
  return 0
}

#####################
convert_crtkeyinc() {
  # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
  # inline in vhost, need to move them to their own include file for acmetool.sh at
  # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
  local cc_vhost="/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" cc_inc="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf"
  acme_vhost_awk include "$cc_vhost" > /dev/null
  case $? in
    0)
      # the include first: until the vhost is replaced it keeps its inline lines
      mkdir -p "${cc_inc%/*}"
      acme_replace_file "$cc_inc" acme_vhost_awk include "$cc_vhost" && acme_replace_file "$cc_vhost" acme_vhost_awk vhost "$cc_vhost" || return 1
      ;;
    3) ;;
    *)
      echo "failed: can not tell which SSL certificate lines in $cc_vhost are for $vhostname"
      echo "move that server block's ssl_certificate lines to $cc_inc by hand,"
      echo "put include $cc_inc; in their place, then run this command again"
      return 1
      ;;
  esac
  if [ -f "$cc_inc" ]; then
    echo "cat $cc_inc"
    cat "$cc_inc"
  fi
  return 0
}

#####################
acme_crtkeyinc_paths() {
  # point ${vhostname}.crt.key.conf at the acme.sh cert files for KEYLENGTH
  # (ECC_SUFFIX is empty for RSA) in place of the self-signed cert files
  crtkeyinc_file="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf"
  crtkeyinc_path="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}"
  if [ ! -f "$crtkeyinc_file" ]; then
    return
  fi
  sed -i -e "s|${crtkeyinc_path}.crt|${crtkeyinc_path}-acme${ECC_SUFFIX}.cer|" \
    -e "s|${crtkeyinc_path}.key|${crtkeyinc_path}-acme${ECC_SUFFIX}.key|" \
    -e "s|${crtkeyinc_path}-trusted.crt|${crtkeyinc_path}-acme${ECC_SUFFIX}.cer|" "$crtkeyinc_file" || return
  # a single cert include still serving the other key type's acme cert after
  # KEYLENGTH changed between RSA and ECDSA: serve the new cert. Dual cert
  # includes are rewritten by convert_dualcrtkeyinclive/convert_dualcrtkeyinctest.
  # Switch only to an issued live acme.sh cert, never to a staging (test) cert.
  if [[ "$ECC_SUFFIX" ]]; then
    crtkeyinc_oldsuffix=''
  else
    crtkeyinc_oldsuffix='-ecc'
  fi
  if [[ "$DUALCERTS" != [yY] ]] && acme_crtkeyinc_switchable "$crtkeyinc_file" "$crtkeyinc_path" "$crtkeyinc_oldsuffix"; then
    crtkeyinc_acmedir="${ACMECERTHOME}${vhostname}${ECC_ACMEHOMESUFFIX}"
    crtkeyinc_api=$(acme_confval "${crtkeyinc_acmedir}/${vhostname}.conf" Le_API)
    if [[ -z "$crtkeyinc_api" || "$crtkeyinc_api" = *staging* || "$crtkeyinc_api" = *test* || ! -s "${crtkeyinc_acmedir}/${vhostname}.cer" ]]; then
      echo "$KEYLENGTH cert not switched into $crtkeyinc_file: no live acme.sh cert in $crtkeyinc_acmedir"
    else
      sed -i -e "s|${crtkeyinc_path}-acme${crtkeyinc_oldsuffix}.cer|${crtkeyinc_path}-acme${ECC_SUFFIX}.cer|" \
        -e "s|${crtkeyinc_path}-acme${crtkeyinc_oldsuffix}.key|${crtkeyinc_path}-acme${ECC_SUFFIX}.key|" "$crtkeyinc_file" || return
      echo "switched $crtkeyinc_file to the $KEYLENGTH acme.sh cert"
      # keymigrate removes the previous cert itself
      if [[ -z "$km_d" ]]; then
        echo "stop renewing the previous unused acme.sh cert with:"
        echo "$SCRIPT_DIR/acmetool.sh keymigrate $vhostname live"
      fi
    fi
  fi
}

#####################
crtkeyinc_trusted_on() {
  # uncomment ssl_trusted_certificate in the vhost's crt.key.conf include when
  # none is active (nginx refuses a duplicate ssl_trusted_certificate). A dual
  # cert include keeps its RSA and ECDSA lines commented beside the combined
  # dualcert line: comment them again where an older acmetool uncommented them.
  # convert_dualcrtkeyinclive / convert_dualcrtkeyinctest rewrite dual includes
  ctt_file="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf"
  if grep -qs '^[[:space:]]*ssl_trusted_certificate[[:space:]].*-dualcert-rsa-ecc\.cer;' "$ctt_file"; then
    sed -i 's|^\([[:space:]]*\)ssl_trusted_certificate\([[:space:]].*-acme\(-ecc\)\{0,1\}\.cer;\)|\1#ssl_trusted_certificate\2|' "$ctt_file"
  elif ! grep -qs -- '-dualcert-rsa-ecc.cer' "$ctt_file" && ! grep -qs '^[[:space:]]*ssl_trusted_certificate[[:space:]]' "$ctt_file"; then
    # only one line, the acme.sh cert's own when there is a choice
    ctt_line=$(awk -v cert="/${vhostname}-acme${ECC_SUFFIX}.cer;" '/#ssl_trusted_certificate/ {
      if (!first) first = NR
      if (!own && index($0, cert)) own = NR
    } END { if (first) print (own ? own : first) }' "$ctt_file")
    if [[ "$ctt_line" ]]; then
      sed -i "${ctt_line}s|#ssl_trusted_certificate|ssl_trusted_certificate|" "$ctt_file"
    fi
  fi
}

#####################
acme_crtkeyinc_reload() {
  # acme_crtkeyinc_reload <previous include>: reload nginx with the new crt.key.conf include,
  # or put the previous one back when nginx -t fails. The argument is the previous text with
  # an x after it, which keeps its last newlines, or nothing when there was no include
  local acr_file="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" acr_test
  if acr_test=$(/usr/local/sbin/nginx -t 2>&1); then
    /usr/bin/ngxreload
    return
  fi
  acr_test=$(printf '%s\n' "$acr_test" | grep -m1 'emerg')
  echo "failed: nginx -t failed with the new $acr_file, nginx was not reloaded: $acr_test"
  if [[ -z "$1" ]]; then
    echo "there was no such file before, check it"
  elif acme_replace_file "$acr_file" printf '%s' "${1%x}"; then
    echo "the previous $acr_file is back: the new SSL certificate is not in use and this order counts as failed"
  else
    echo "ERROR: could not put the previous $acr_file back, check it before nginx restarts"
  fi
  return 1
}

#####################
acme_crtkeyinc_switch() {
  # point the vhost's crt.key.conf include at the acme.sh cert after --installcert
  # wrote its files, so the include never names files that do not exist yet
  local acs_file="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" acs_before
  if [[ "$INSTALL_RC" != '0' ]]; then
    echo "failed: acme.sh --installcert exited $INSTALL_RC, the SSL include was not switched"
    return 0
  fi
  if [ ! -f "$acs_file" ]; then
    echo "no $acs_file: check that the vhost uses the installed SSL certificate files"
    return 0
  fi
  acs_before=$(cat "$acs_file"; echo x)
  acme_crtkeyinc_paths || return
  if [[ "$CRTKEYINC_TRUSTED" = [yY] ]]; then
    crtkeyinc_trusted_on || return
  fi
  grep -E 'ssl_dhparam|ssl_certificate|ssl_certificate_key|ssl_trusted_certificate' "$acs_file" | tee "/usr/local/nginx/conf/ssl/${vhostname}/acme-vhost-config.txt"
  # --installcert already reloaded nginx when the include was switched before
  if [[ "$(cat "$acs_file"; echo x)" = "$acs_before" || ! -f /usr/bin/ngxreload ]]; then
    return 0
  fi
  acme_crtkeyinc_reload "$acs_before"
}

#####################
convert_dualcrtkeyinclive() {
local cdi_file="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" cdi_before=''
# a failed step returns its exit code, which the order function reports (DUALINC_RC)
# the combined cert file first: the include names it
acme_replace_file "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-dualcert-rsa-ecc.cer" cat "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.cer" "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.cer" || return
if [ -f "$cdi_file" ]; then
  cdi_before=$(cat "$cdi_file"; echo x)
fi
acme_replace_file "$cdi_file" cat <<EOF || return
  ssl_dhparam /usr/local/nginx/conf/ssl/${vhostname}/dhparam.pem;
  ssl_certificate      /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.cer;
  ssl_certificate_key  /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.key;

  ssl_certificate      /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.cer;
  ssl_certificate_key  /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.key;
  
  #ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.cer;
  #ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.cer;
  ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-dualcert-rsa-ecc.cer;
EOF
echo
echo "setup ssl_trusted_certificate dual cert version:"
echo "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-dualcert-rsa-ecc.cer"
echo
# reload so nginx serves the 2nd (ECDSA) ssl_certificate pair now: the last
# acme.sh --installcert reloadCmd ran before this crt.key.conf was written.
# ngxreload (systemd kill -s HUP) exits 0 on a bad config, so nginx -t is the check
if [ -f /usr/bin/ngxreload ]; then
  acme_crtkeyinc_reload "$cdi_before" || return
fi
}

#####################
convert_dualcrtkeyinctest() {
local cdi_file="/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" cdi_before=''
# a failed step returns its exit code, which the order function reports (DUALINC_RC)
# the combined cert file first: the include names it
acme_replace_file "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-dualcert-rsa-ecc.cer" cat "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.cer" "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.cer" || return
if [ -f "$cdi_file" ]; then
  cdi_before=$(cat "$cdi_file"; echo x)
fi
acme_replace_file "$cdi_file" cat <<EOF || return
  ssl_dhparam /usr/local/nginx/conf/ssl/${vhostname}/dhparam.pem;
  ssl_certificate      /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.cer;
  ssl_certificate_key  /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.key;

  ssl_certificate      /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.cer;
  ssl_certificate_key  /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.key;
  
  #ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.cer;
  #ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.cer;
  #ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-dualcert-rsa-ecc.cer;
EOF
echo
echo "setup ssl_trusted_certificate dual cert version:"
echo "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-dualcert-rsa-ecc.cer"
echo
# reload so nginx serves the 2nd (ECDSA) ssl_certificate pair now: the last
# acme.sh --installcert reloadCmd ran before this crt.key.conf was written.
# ngxreload (systemd kill -s HUP) exits 0 on a bad config, so nginx -t is the check
if [ -f /usr/bin/ngxreload ]; then
  acme_crtkeyinc_reload "$cdi_before" || return
fi
}

#####################
sslvhostsetup() {
  HTTPSONLY=$1
  CHECKFORWP=$2

  echo
  echo "[self-signed ssl cert check] required by acmetool.sh"
  echo

  if [ ! -f /usr/local/nginx/conf/ssl ]; then
    mkdir -p /usr/local/nginx/conf/ssl
  fi
  
  # check if self-signed ssl certificate files exist and if not generate them
  # otherwise, if user created the nginx vhost prior to running acmetool.sh with
  # self-signed ssl cert prompt answered as no, these self-signed ssl certificates
  # that acmetool.sh relies on initially won't exist and result in file not found
  # errors https://community.centminmod.com/posts/36759/
  if [[ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" || ! -f "/usr/local/nginx/conf/ssl/${vhostname}/dhparam.pem" || ! -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt" || ! -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key" ]]; then
    gen_selfsigned "$vhostname" || return 1
  else
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/dhparam.pem" ]; then
      echo "[self-signed ssl] /usr/local/nginx/conf/ssl/${vhostname}/dhparam.pem exists"
    fi
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt" ]; then
      echo "[self-signed ssl] /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt exists"
    fi
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key" ]; then
      echo "[self-signed ssl] /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key exists"
    fi
  fi

  echo
  echo "[sslvhostsetup] create /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"
  echo

# Support secondary dedicated IP configuration for centmin mod
# nginx vhost generator, so out of the box, new nginx vhosts 
# generated will use the defined SECOND_IP=111.222.333.444 where
# the IP is a secondary IP addressed added to the server.
# You define SECOND_IP variable is centmin mod persistent config
# file outlined at https://centminmod.com/upgrade.html#persistent
# you manually creat the file at /etc/centminmod/custom_config.inc
# and add SECOND_IP=yoursecondary_IPaddress variable to it which
# will be registered with nginx vhost generator routine so that 
# any new nginx vhosts created via centmin.sh menu option 2 or
# /usr/bin/nv or centmin.sh menu option 22, will have pre-defined
# SECOND_IP ip address set in the nginx vhost's listen directive
#
# also check if system can resolve to a public IPv6 address to determine
# if nginx vhost should support IPv6 listen directive
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo
  echo "VPS_IPSIX_CHECK_DISABLE=$VPS_IPSIX_CHECK_DISABLE"
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] ]]; then
  IP_SYSTEM_CHECK_V4=$(curl -4s${CURL_TIMEOUTS} -A "${CURL_AGENT} Nginx Vhost Listener IPv4 CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
  IP_SYSTEM_CHECK_V6=$(curl -6s${CURL_TIMEOUTS} -A "${CURL_AGENT} Nginx Vhost Listener IPv6 CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
  if [ ! -f /usr/bin/ipcalc ]; then
    yum -q -y install ipcalc
    IP_SYSTEM_VALIDATE_V4=$(/usr/bin/ipcalc -s4c "$IP_SYSTEM_CHECK_V4" >/dev/null 2>&1; echo $?)
    IP_SYSTEM_VALIDATE_V6=$(/usr/bin/ipcalc -s6c "$IP_SYSTEM_CHECK_V6" >/dev/null 2>&1; echo $?)
  elif [ -f /usr/bin/ipcalc ]; then
    IP_SYSTEM_VALIDATE_V4=$(/usr/bin/ipcalc -s4c "$IP_SYSTEM_CHECK_V4" >/dev/null 2>&1; echo $?)
    IP_SYSTEM_VALIDATE_V6=$(/usr/bin/ipcalc -s6c "$IP_SYSTEM_CHECK_V6" >/dev/null 2>&1; echo $?)
  fi
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo "IP_SYSTEM_VALIDATE_V4=$IP_SYSTEM_VALIDATE_V4"
  echo "IP_SYSTEM_VALIDATE_V6=$IP_SYSTEM_VALIDATE_V6"
fi
if [[ -z "$SECOND_IP" ]]; then
  DEDI_IP=""
  # if VPS_IPSIX_CHECK_DISABLE=y then set default ipv4 listener
  # if VPS_IPSIX_CHECK_DISABLE != y then set listeners based on
  # IP_SYSTEM_VALIDATE_V4 and IP_SYSTEM_VALIDATE_V6 values where
  # 0 = valid and 1 = not valid
  if [[ "$VPS_IPSIX_CHECK_DISABLE" = [yY] ]]; then
    DEDI_LISTEN="listen   80;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V4" -eq '0' ]]; then
    DEDI_LISTEN="listen   80;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V4" -ne '0' ]]; then
    DEDI_LISTEN=""
  fi
  if [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V6" -eq '0' ]]; then
    DEDI_LISTEN_V6="listen   [::]:80;"
    DEDI_LISTEN_V6_ESCAPED=$(echo "$DEDI_LISTEN_V6" | sed 's/\[/\\[/g; s/\]/\\]/g')
    DEDI_LISTEN_HTTPS_V6="listen   [::]:443 ssl http2;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V6" -ne '0' ]]; then
    DEDI_LISTEN_V6=""
    DEDI_LISTEN_V6_ESCAPED=""
  else
    DEDI_LISTEN_V6=""
    DEDI_LISTEN_V6_ESCAPED=""
  fi
elif [[ "$SECOND_IP" ]]; then
  DEDI_IP=$(echo $(echo ${SECOND_IP}:))
  DEDI_LISTEN="listen   ${DEDI_IP}80;"
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo "DEDI_LISTEN=$DEDI_LISTEN"
  echo "DEDI_LISTEN_V6=$DEDI_LISTEN_V6"
fi

if [ ! -f /usr/local/nginx/conf/ssl_include.conf ]; then
cat > "/usr/local/nginx/conf/ssl_include.conf"<<EVS
ssl_session_cache      shared:SSL:10m;
ssl_session_timeout    60m;
ssl_protocols  TLSv1 TLSv1.1 TLSv1.2;  
EVS
fi

if [ ! -s "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
acme_replace_file "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" cat <<EVT || return 1
  ssl_dhparam /usr/local/nginx/conf/ssl/${vhostname}/dhparam.pem;
  ssl_certificate      /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt;
  ssl_certificate_key  /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key;
  #ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-trusted.crt;
EVT
fi

detectcustom_webroot $CUSTOM_WEBROOT $vhostname

###  ##############################################################
if [[ "$HTTPSONLY" = 'https' && "$CHECKFORWP" = 'wp' ]]; then
  echo "[wp] backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
  cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1 >/dev/null 2>&1
  #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1

# remove 1st 12 lines of wp generated yourdomain.com.ssl.conf
# and insert http to https redirect
# single ssl vhost at yourdomain.com.ssl.conf
echo "[wp] create /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"
# a vhost that already has the redirect, i.e. a 2nd wplived run, is not cut again
if ! grep -qE '^##?x# HTTPS-DEFAULT' "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"; then
if ! sed '1,12d' "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" > "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf-wp2"; then
  echo "failed: could not write /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf-wp2, the vhost is unchanged"
  return 1
fi
acme_replace_file "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" cat - "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf-wp2" <<ESU || return 1
# Centmin Mod Getting Started Guide
# must read https://centminmod.com/getstarted.html
# For HTTP/2 SSL Setup
# read https://centminmod.com/letsencrypt-freessl.html

# redirect from www to non-www  forced SSL
# uncomment, save file and restart Nginx to enable
# if unsure use return 302 before using return 301
##x# HTTPS-DEFAULT
#x# server {
#x#   $DEDI_LISTEN
#x#   $DEDI_LISTEN_V6
#x#   server_name ${vhostname} www.${vhostname};
#x#   return 302 https://${vhostname}\$request_uri;
#x#   root /home/nginx/domains/$vhostname/public;
#x#   include /usr/local/nginx/conf/staticfiles.conf;
#x# }
ESU
rm -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf-wp2"
fi

if [[ ! -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" && -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
  # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
  # inline in vhost, need to move them to their own include file for acmetool.sh at
  # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
  convert_crtkeyinc || return 1
elif [[ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" && -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
  convert_crtkeyinc || return 1
fi

###  ##############################################################
elif [[ "$HTTPSONLY" = 'https' && -z "$CHECKFORWP" ]]; then
  echo "[non-wp] backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
  cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1 >/dev/null 2>&1
  #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1

if [[ ! -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" && -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
  # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
  # inline in vhost, need to move them to their own include file for acmetool.sh at
  # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
  convert_crtkeyinc || return 1
elif [[ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" && -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
  convert_crtkeyinc || return 1
fi

if [[ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" && ! "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
# insert http to https redirect if yourdomain.com.ssl.conf exists
# single ssl vhost at yourdomain.com.ssl.conf
if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
  if [[ ! "$(grep '^#x# HTTPS-DEFAULT' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
acme_replace_file "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" cat - "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" <<ESV || return 1
# Centmin Mod Getting Started Guide
# must read https://centminmod.com/getstarted.html
# For HTTP/2 SSL Setup
# read https://centminmod.com/letsencrypt-freessl.html

# redirect from www to non-www  forced SSL
# uncomment, save file and restart Nginx to enable
# if unsure use return 302 before using return 301
##x# HTTPS-DEFAULT
#x# server {
#x#   $DEDI_LISTEN
#x#   $DEDI_LISTEN_V6
#x#   server_name ${vhostname} www.${vhostname};
#x#   return 302 https://${vhostname}\$request_uri;
#x#   root /home/nginx/domains/$vhostname/public;
#x#   include /usr/local/nginx/conf/staticfiles.conf;
#x# }
ESV
  fi # check for ^#x# HTTPS-DEFAULT to indicate an exisiting HTTPS default ssl vhost
fi

elif [ ! -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then

# single ssl vhost at yourdomain.com.ssl.conf
echo "create /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"
nginx_httptwo_directive
acme_replace_file "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" cat <<ESS || return 1
# Centmin Mod Getting Started Guide
# must read https://centminmod.com/getstarted.html
# For HTTP/2 SSL Setup
# read https://centminmod.com/letsencrypt-freessl.html

# redirect from www to non-www  forced SSL
# uncomment, save file and restart Nginx to enable
# if unsure use return 302 before using return 301
##x# HTTPS-DEFAULT
#x# server {
#x#   $DEDI_LISTEN
#x#   $DEDI_LISTEN_V6
#x#   server_name ${vhostname} www.${vhostname};
#x#   return 302 https://${vhostname}\$request_uri;
#x#   root /home/nginx/domains/$vhostname/public;
#x#   include /usr/local/nginx/conf/staticfiles.conf;
#x# }

server {
  listen ${DEDI_IP}443 $LISTENOPT;
  $DEDI_LISTEN_HTTPS_V6
  $HTTPTWO_ON
  server_name $vhostname www.$vhostname;

  include /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf;
  include /usr/local/nginx/conf/ssl_include.conf;

  $CFAUTHORIGINPULL_INCLUDES
  $HTTPTWO_MAXFIELDSIZE
  $HTTPTWO_MAXHEADERSIZE
  $HTTPTWO_MAXREQUESTS
  # mozilla recommended
  ssl_ciphers ${TLSONETHREE_CIPHERS}ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:DHE-RSA-AES128-GCM-SHA256:DHE-RSA-AES256-GCM-SHA384;
  ssl_prefer_server_ciphers   on;
  $SPDY_HEADER

  # before enabling HSTS line below read centminmod.com/nginx_domain_dns_setup.html#hsts
  #add_header Strict-Transport-Security "max-age=31536000; includeSubdomains;";
  #add_header X-Frame-Options SAMEORIGIN;
  add_header X-Xss-Protection "1; mode=block" always;
  add_header X-Content-Type-Options "nosniff" always;
  #add_header Referrer-Policy "strict-origin-when-cross-origin";
  #add_header Permissions-Policy "accelerometer=(), camera=(), geolocation=(), gyroscope=(), magnetometer=(), microphone=(), payment=(), usb=()";
  $COMP_HEADER;
  ssl_buffer_size 16k;
  ssl_session_tickets on;
  
  # enable ocsp stapling
  #resolver 8.8.8.8 8.8.4.4 1.1.1.1 1.0.0.1 valid=10m;
  #resolver_timeout 10s;
  #ssl_stapling off;
  #ssl_stapling_verify off;

# ngx_pagespeed & ngx_pagespeed handler
#include /usr/local/nginx/conf/pagespeed.conf;
#include /usr/local/nginx/conf/pagespeedhandler.conf;
#include /usr/local/nginx/conf/pagespeedstatslog.conf;

  # limit_conn limit_per_ip 16;
  # ssi  on;

  access_log /home/nginx/domains/$vhostname/log/access.log $NGX_LOGFORMAT buffer=256k flush=5m;
  #access_log /home/nginx/domains/$vhostname/log/access.json main_json buffer=256k flush=5m;
  error_log /home/nginx/domains/$vhostname/log/error.log;

  include /usr/local/nginx/conf/autoprotect/$vhostname/autoprotect-$vhostname.conf;
  root /home/nginx/domains/$vhostname/public;
  # uncomment cloudflare.conf include if using cloudflare for
  # server and/or vhost site
  #include /usr/local/nginx/conf/cloudflare.conf;
  include /usr/local/nginx/conf/503include-main.conf;

  location / {
  include /usr/local/nginx/conf/503include-only.conf;

# block common exploits, sql injections etc
#include /usr/local/nginx/conf/block.conf;

  # Enables directory listings when index file not found
  #autoindex  on;

  # Shows file listing times as local time
  #autoindex_localtime on;

  # Wordpress Permalinks example
  #try_files \$uri \$uri/ /index.php?q=\$uri&\$args;

  }

  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  include /usr/local/nginx/conf/drop.conf;
  #include /usr/local/nginx/conf/errorpage.conf;
  include /usr/local/nginx/conf/vts_server.conf;
}
ESS
fi

###  ##############################################################
elif [[ "$HTTPSONLY" != 'https' && -z "$CHECKFORWP" ]]; then

if [[ ! -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" && -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
  # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
  # inline in vhost, need to move them to their own include file for acmetool.sh at
  # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
  convert_crtkeyinc || return 1
elif [[ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" && -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
  convert_crtkeyinc || return 1
fi

if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
  echo
  echo "skip /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf creation"
  echo "already exists"
  echo
elif [ ! -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
nginx_httptwo_directive
acme_replace_file "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" cat <<ESS || return 1
# Centmin Mod Getting Started Guide
# must read https://centminmod.com/getstarted.html
# For HTTP/2 SSL Setup
# read https://centminmod.com/nginx_configure_https_ssl_HTTP/2.html

# redirect from www to non-www  forced SSL
# uncomment, save file and restart Nginx to enable
# if unsure use return 302 before using return 301
# server {
#       listen   ${DEDI_IP}80;
#       $DEDI_LISTEN_V6
#       server_name ${vhostname} www.${vhostname};
#       return 302 https://${vhostname}\$request_uri;
# }

server {
  listen ${DEDI_IP}443 $LISTENOPT;
  $DEDI_LISTEN_HTTPS_V6
  $HTTPTWO_ON
  server_name $vhostname www.$vhostname;

  include /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf;
  include /usr/local/nginx/conf/ssl_include.conf;

  $CFAUTHORIGINPULL_INCLUDES
  $HTTPTWO_MAXFIELDSIZE
  $HTTPTWO_MAXHEADERSIZE
  $HTTPTWO_MAXREQUESTS
  # mozilla recommended
  ssl_ciphers ${TLSONETHREE_CIPHERS}ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:DHE-RSA-AES128-GCM-SHA256:DHE-RSA-AES256-GCM-SHA384;
  ssl_prefer_server_ciphers   on;
  $SPDY_HEADER
  
  # before enabling HSTS line below read centminmod.com/nginx_domain_dns_setup.html#hsts
  #add_header Strict-Transport-Security "max-age=31536000; includeSubdomains;";
  #add_header X-Frame-Options SAMEORIGIN;
  add_header X-Xss-Protection "1; mode=block" always;
  add_header X-Content-Type-Options "nosniff" always;
  #add_header Referrer-Policy "strict-origin-when-cross-origin";
  #add_header Permissions-Policy "accelerometer=(), camera=(), geolocation=(), gyroscope=(), magnetometer=(), microphone=(), payment=(), usb=()";
  $COMP_HEADER;
  ssl_buffer_size 16k;
  ssl_session_tickets on;
  
  # enable ocsp stapling
  #resolver 8.8.8.8 8.8.4.4 1.1.1.1 1.0.0.1 valid=10m;
  #resolver_timeout 10s;
  #ssl_stapling off;
  #ssl_stapling_verify off;

# ngx_pagespeed & ngx_pagespeed handler
#include /usr/local/nginx/conf/pagespeed.conf;
#include /usr/local/nginx/conf/pagespeedhandler.conf;
#include /usr/local/nginx/conf/pagespeedstatslog.conf;

  # limit_conn limit_per_ip 16;
  # ssi  on;

  access_log /home/nginx/domains/$vhostname/log/access.log $NGX_LOGFORMAT buffer=256k flush=5m;
  #access_log /home/nginx/domains/$vhostname/log/access.json main_json buffer=256k flush=5m;
  error_log /home/nginx/domains/$vhostname/log/error.log;

  include /usr/local/nginx/conf/autoprotect/$vhostname/autoprotect-$vhostname.conf;
  root $WEBROOTPATH;
  # uncomment cloudflare.conf include if using cloudflare for
  # server and/or vhost site
  #include /usr/local/nginx/conf/cloudflare.conf;
  include /usr/local/nginx/conf/503include-main.conf;

  location / {
  include /usr/local/nginx/conf/503include-only.conf;

# block common exploits, sql injections etc
#include /usr/local/nginx/conf/block.conf;

  # Enables directory listings when index file not found
  #autoindex  on;

  # Shows file listing times as local time
  #autoindex_localtime on;

  # Wordpress Permalinks example
  #try_files \$uri \$uri/ /index.php?q=\$uri&\$args;

  }

  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  include /usr/local/nginx/conf/drop.conf;
  #include /usr/local/nginx/conf/errorpage.conf;
  include /usr/local/nginx/conf/vts_server.conf;
}
ESS
fi # if ssl vhost exists
fi

  if [ -f /usr/bin/ngxreload ]; then
    /usr/bin/ngxreload
  fi
  return 0
}

#####################
acme_order_report() {
  # acme_order_report [<ECDSA 256 hand-off exit code>]: after the 1st cert order succeeded,
  # print the order's result. Each failed part prints its own line (a failed hand-off
  # does not hide a failed --installcert), and any failed part fails this, so a failed
  # order sends no pushover alert.
  local aor_ok='y'
  if [[ "${1:-0}" != '0' ]]; then
    echo "failed: the ECDSA 256 cert renewal exited $1"
    aor_ok='n'
  fi
  if [[ "$INSTALL_RC" != '0' ]]; then
    echo "failed: acme.sh --installcert exited $INSTALL_RC, nginx may still serve the previous certificate"
    aor_ok='n'
  fi
  if [[ "$DUALINC_RC" != '0' ]]; then
    echo "failed: switching the SSL include exited $DUALINC_RC, check nginx -t"
    aor_ok='n'
  fi
  # acme.sh exits 2 for a 2nd cert it skipped as still valid, and the ECDSA 256 hand-off
  # sets 2 when it leaves that cert to acme.sh; no 2nd cert order leaves it empty
  case $DUAL_LECHECK in
    ''|0|2) ;;
    *)
      echo "failed: the 2nd SSL cert order exited $DUAL_LECHECK, the dual SSL include was not switched"
      aor_ok='n'
      ;;
  esac
  if [[ "$aor_ok" = 'y' ]]; then
    echo "letsencrypt ssl certificate setup completed"
  fi
  echo "ssl certs located at: /usr/local/nginx/conf/ssl/${vhostname}"
  [[ "$aor_ok" = 'y' ]]
}

#####################
issue_acme() {
  local INSTALL_RC=0 DUALINC_RC=0
  check_acmeinstall
  # split domains for SAN SSL certs
  split_domains "$vhostname"
  if [[ "$vhostname" != "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${vhostname}.ssl.conf"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${SSLVHOST_CONFIGFILENAME}"
    WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    LE_WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    VHOST_ALREADYSET='n'
  elif [[ "$vhostname" = "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${MAIN_HOSTNAMEVHOSTSSLFILE}"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${MAIN_HOSTNAMEVHOSTSSLFILE}"
    WEBROOTPATH_OPT="/usr/local/nginx/html"
    LE_WEBROOTPATH_OPT="/usr/local/nginx/html"
    if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
      echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
      VHOST_ALREADYSET='y'
    fi
  fi

  # before anything edits the vhosts
  acme_vhost_backup || return 1

  if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]]; then
    WEBROOTPATH_VAR=""
  else
    WEBROOTPATH_VAR=" -w ${LE_WEBROOTPATH_OPT}"
  fi

  # if webroot path directory does not exists 
  # + ssl vhost file does not exist
  if [[ ! -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + no ssl_certificate line exists in the non-https vhost file
  elif [[ -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" != '0' ]]; then
    sslopts_check
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificates line exists in non-https vhost file
  elif [[ -d "$WEBROOTPATH_OPT" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" = '0' ]] && [[ ! -f "$SSLVHOST_CONFIG" ]]; then
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
    mv "$SSLVHOST_CONFIG" "${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
    SSLVHOST_CONFIG="${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
  fi

  # if webroot path directory exists 
  # + vhostname value exists 
  # + ssl vhost file exists 
  # + not main hostname VHOST_ALREADYSET
  if [[ -d "$WEBROOTPATH_OPT" && ! -z "$vhostname" && -f "$SSLVHOST_CONFIG" && "$VHOST_ALREADYSET" != 'y' ]]; then
    check_dns "$vhostname"
    if [[ "$TOPLEVEL" = [yY] ]]; then
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
        # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
        # duplicate and order a new cert at its next renew
        [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
      else
        DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
      fi
    else
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
      else
        DOMAINOPT="-d ${vhostname}"
      fi
    fi
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplived' || "$testcert" = 'wptestd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https wp || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi        
      fi
    fi
    if [[ "$testcert" != 'lived' || "$testcert" != 'd' || "$testcert" != 'wplived' || "$testcert" != 'wpd' ]]; then
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
        acme_vhost_names "/usr/local/nginx/conf/conf.d/$vhostname.conf" || return 1
        echo "grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf""
        grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf"
      fi
      if [[ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
        # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
        # inline in vhost, need to move them to their own include file for acmetool.sh at
        # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
        convert_crtkeyinc || return 1
      fi
    fi
    acme_vhost_names || return 1
    echo "grep 'root' $SSLVHOST_CONFIG"
    grep 'root' "$SSLVHOST_CONFIG"
    /usr/bin/ngxreload >/dev/null 2>&1
    echo
    echo "-----------------------------------------------------------"
    echo "issue & install letsencrypt ssl certificate for $vhostname"
    echo "-----------------------------------------------------------"
    # if the option flag = live is not passed on command line, the issuance uses the
    # staging test ssl certificates
    echo "testcert value = $testcert"
    if [[ "$testcert" = 'live' || "$testcert" = 'lived' || "$testcert" != 'd' ]] && [[ "$testcert" != 'wplive' && "$testcert" != 'wplived' && "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ ! -z "$testcert" ]]; then
     echo "${ACMEBINARY}${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplive' || "$testcert" = 'wplived' || "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ "$testcert" != 'd' ]] && [[ ! -z "$testcert" ]]; then
      echo "wp routine detected use reissue instead via --force"
     echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    else
     testcert_dual=y
     echo "${ACMEBINARY}${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      if [[ "$LECHECK" = '0' ]]; then
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'wptestd' || "$testcert" = 'd' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    fi
    # LECHECK=$?
    echo "LECHECK = $LECHECK"
    if [[ "$LECHECK" = '0' ]]; then
    echo
    echo "-----------------------------------------------------------"
    echo "install cert"
    echo "-----------------------------------------------------------"
    # ensure directory exists before installing and copying ssl cert files
    # to /usr/local/nginx/conf/ssl/${vhostname}
    if [ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" ]; then
      mkdir -p "/usr/local/nginx/conf/ssl/${vhostname}"
    fi
    echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}"
    "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG} || INSTALL_RC=$?
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" ]; then
      chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
    fi
    acme_crtkeyinc_switch || DUALINC_RC=$?
    if [ -f "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log" ]; then
      echo "rm -rf ${ACMECERTHOME}/${vhostname}" >> "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log"
      echo "rm -rf ${ACMECERTHOME}/${vhostname}_ecc" >> "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log"
    fi
    # dual cert routine start
    if [[ "$DUALCERTS" = [yY] && "$DUAL_LECHECK" -eq '0' ]]; then
            echo
            echo "install 2nd SSL cert issued for dual ssl cert config"
            echo
      echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL}"
      "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL} || INSTALL_RC=$?
      if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" ]; then
        chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key"
      fi
      # a failed install does not switch to the dual SSL include: it would
      # point nginx at a missing or stale cert and fail its next reload
      if [[ "$INSTALL_RC" != '0' ]]; then
        echo "failed: acme.sh --installcert exited $INSTALL_RC, the dual SSL include was not switched"
      elif [[ "$testcert_dual" = [yY] ]]; then
        convert_dualcrtkeyinctest || DUALINC_RC=$?
      else
        convert_dualcrtkeyinclive || DUALINC_RC=$?
      fi
    fi
    # dual cert routine end
    # allow it to be repopulated each time with $vhostname
    # rm -rf "${ACMECERTHOME}reload.sh"
    echo
    if acme_order_report; then
      pushover_alert $vhostname
    fi
    backup_acme $vhostname
    echo
    echo "openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer""
    openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
    listlogs
    echo
    elif [[ "$LECHECK" = '1' ]]; then
      listlogs
      echo
    elif [[ "$LECHECK" = '2' ]]; then
      echo
      echo "issue skipped as ssl cert still valid"
      listlogs
      echo
    fi  # reloadcmd_setup
  fi
  [[ "$INSTALL_RC" = '0' ]] || return "$INSTALL_RC"
  [[ "$DUALINC_RC" = '0' ]] || return "$DUALINC_RC"
  [[ "${LECHECK:-0}" = [02] && "${DUAL_LECHECK:-0}" = [02] ]] || return 1
}

#####################
reissue_acme() {
  local INSTALL_RC=0 DUALINC_RC=0
  check_acmeinstall
  # split domains for SAN SSL certs
  split_domains "$vhostname"
  if [[ "$vhostname" != "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${vhostname}.ssl.conf"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${SSLVHOST_CONFIGFILENAME}"
    WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    LE_WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    VHOST_ALREADYSET='n'
  elif [[ "$vhostname" = "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${MAIN_HOSTNAMEVHOSTSSLFILE}"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${MAIN_HOSTNAMEVHOSTSSLFILE}"
    WEBROOTPATH_OPT="/usr/local/nginx/html"
    LE_WEBROOTPATH_OPT="/usr/local/nginx/html"
    if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
      echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
      VHOST_ALREADYSET='y'
    fi
  fi

  # before anything edits the vhosts
  acme_vhost_backup || return 1

  if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]]; then
    WEBROOTPATH_VAR=""
  else
    WEBROOTPATH_VAR=" -w ${LE_WEBROOTPATH_OPT}"
  fi

  # if webroot path directory does not exists 
  # + ssl vhost file does not exist
  if [[ ! -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + no ssl_certificate line exists in the non-https vhost file
  elif [[ -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" != '0' ]]; then
    sslopts_check
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificates line exists in non-https vhost file
  elif [[ -d "$WEBROOTPATH_OPT" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" = '0' ]] && [[ ! -f "$SSLVHOST_CONFIG" ]]; then
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
    mv "$SSLVHOST_CONFIG" "${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
    SSLVHOST_CONFIG="${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
  fi

  # if webroot path directory exists 
  # + vhostname value exists 
  # + ssl vhost file exists 
  # + not main hostname VHOST_ALREADYSET
  if [[ -d "$WEBROOTPATH_OPT" && ! -z "$vhostname" && -f "$SSLVHOST_CONFIG" && "$VHOST_ALREADYSET" != 'y' ]]; then
    check_dns "$vhostname"
    if [[ "$TOPLEVEL" = [yY] ]]; then
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
        # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
        # duplicate and order a new cert at its next renew
        [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
      else
        DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
      fi
    else
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
      else
        DOMAINOPT="-d ${vhostname}"
      fi
    fi
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplived' || "$testcert" = 'wptestd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https wp || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi        
      fi
    fi
    if [[ "$testcert" != 'lived' || "$testcert" != 'd' || "$testcert" != 'wplived' || "$testcert" != 'wpd' ]]; then
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
        acme_vhost_names "/usr/local/nginx/conf/conf.d/$vhostname.conf" || return 1
        echo "grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf""
        grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf"
      fi
      if [[ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
        # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
        # inline in vhost, need to move them to their own include file for acmetool.sh at
        # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
        convert_crtkeyinc || return 1
      fi
    fi
    acme_vhost_names || return 1
    echo "grep 'root' $SSLVHOST_CONFIG"
    grep 'root' "$SSLVHOST_CONFIG"
    /usr/bin/ngxreload >/dev/null 2>&1
    echo
    echo "-----------------------------------------------------------"
    echo "reissue & install letsencrypt ssl certificate for $vhostname"
    echo "-----------------------------------------------------------"
    echo ""$ACMEBINARY" --force --createDomainKey $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT""
    "$ACMEBINARY" --force --createDomainKey $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT"
    # if the option flag = live is not passed on command line, the issuance uses the
    # staging test ssl certificates
    echo "testcert value = $testcert"
    if [[ "$testcert" = 'live' || "$testcert" = 'lived' || "$testcert" != 'd' ]] && [[ "$testcert" != 'wplive' && "$testcert" != 'wplived' && "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ ! -z "$testcert" ]]; then
     echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplive' || "$testcert" = 'wplived' || "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ "$testcert" != 'd' ]] && [[ ! -z "$testcert" ]]; then
      echo "wp routine"
     echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    else
     testcert_dual=y
     echo ""$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      if [[ "$LECHECK" = '0' ]]; then
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo ""$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'wptestd' || "$testcert" = 'd' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    fi
    # LECHECK=$?
    echo "LECHECK = $LECHECK"
    if [[ "$LECHECK" = '0' ]]; then
    echo
    echo "-----------------------------------------------------------"
    echo "install cert"
    echo "-----------------------------------------------------------"
    # ensure directory exists before installing and copying ssl cert files
    # to /usr/local/nginx/conf/ssl/${vhostname}
    if [ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" ]; then
      mkdir -p "/usr/local/nginx/conf/ssl/${vhostname}"
    fi
    echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}"
    "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG} || INSTALL_RC=$?
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" ]; then
      chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
    fi
    acme_crtkeyinc_switch || DUALINC_RC=$?
    # dual cert routine start
    if [[ "$DUALCERTS" = [yY] && "$DUAL_LECHECK" -eq '0' ]]; then
            echo
            echo "install 2nd SSL cert issued for dual ssl cert config"
            echo
      echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL}"
      "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL} || INSTALL_RC=$?
      if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" ]; then
        chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key"
      fi
      # a failed install does not switch to the dual SSL include: it would
      # point nginx at a missing or stale cert and fail its next reload
      if [[ "$INSTALL_RC" != '0' ]]; then
        echo "failed: acme.sh --installcert exited $INSTALL_RC, the dual SSL include was not switched"
      elif [[ "$testcert_dual" = [yY] ]]; then
        convert_dualcrtkeyinctest || DUALINC_RC=$?
      else
        convert_dualcrtkeyinclive || DUALINC_RC=$?
      fi
    fi
    # dual cert routine end
    # allow it to be repopulated each time with $vhostname
    # rm -rf "${ACMECERTHOME}reload.sh"
    echo
    if acme_order_report; then
      pushover_alert $vhostname
    fi
    backup_acme $vhostname
    echo
    echo "openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer""
    openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
    listlogs
    echo
    elif [[ "$LECHECK" = '1' ]]; then
      listlogs
      echo
    elif [[ "$LECHECK" = '2' ]]; then
      echo
      echo "reissue / renewal skipped as ssl cert still valid"
      listlogs
      echo
    fi  # reloadcmd_setup
  fi
  [[ "$INSTALL_RC" = '0' ]] || return "$INSTALL_RC"
  [[ "$DUALINC_RC" = '0' ]] || return "$DUALINC_RC"
  [[ "${LECHECK:-0}" = [02] && "${DUAL_LECHECK:-0}" = [02] ]] || return 1
}

#####################
reissue_acme_only() {
  local INSTALL_RC=0 DUALINC_RC=0
  check_acmeinstall
  # split domains for SAN SSL certs
  split_domains "$vhostname"
  if [[ "$vhostname" != "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${vhostname}.ssl.conf"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${SSLVHOST_CONFIGFILENAME}"
    WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    LE_WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    VHOST_ALREADYSET='n'
  elif [[ "$vhostname" = "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${MAIN_HOSTNAMEVHOSTSSLFILE}"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${MAIN_HOSTNAMEVHOSTSSLFILE}"
    WEBROOTPATH_OPT="/usr/local/nginx/html"
    LE_WEBROOTPATH_OPT="/usr/local/nginx/html"
    if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
      echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
      VHOST_ALREADYSET='y'
    fi
  fi

  # before anything edits the vhosts
  acme_vhost_backup || return 1

  if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]]; then
    WEBROOTPATH_VAR=""
  else
    WEBROOTPATH_VAR=" -w ${LE_WEBROOTPATH_OPT}"
  fi

  # if webroot path directory does not exists 
  # + ssl vhost file does not exist
  # but skip creating nginx vhost as reissue-only is for reissue of SSL certificate
  # and doesn't touch existing Nginx vhosts
  if [[ ! -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} nginx vhost doesn't already exist at"
    echo "$SSLVHOST_CONFIG"
    echo "reissue-only command is for use with existing nginx HTTPS SSL based vhosts only"
    echo "aborting..."
    exit
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + no ssl_certificate line exists in the non-https vhost file
  elif [[ -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" != '0' ]]; then
    echo
    echo "${vhostname} nginx HTTPS SSL vhost doesn't already exist at"
    echo "$SSLVHOST_CONFIG"
    echo "reissue-only command is for use with existing nginx HTTPS SSL based vhosts only"
    echo "aborting..."
    exit
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificates line exists in non-https vhost file
  elif [[ -d "$WEBROOTPATH_OPT" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" = '0' ]] && [[ ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} nginx HTTPS SSL vhost doesn't already exist at"
    echo "$SSLVHOST_CONFIG"
    echo "reissue-only command is for use with existing nginx HTTPS SSL based vhosts only"
    echo "aborting..."
    exit
  fi

  # if webroot path directory exists 
  # + vhostname value exists 
  # + ssl vhost file exists 
  # + not main hostname VHOST_ALREADYSET
  if [[ -d "$WEBROOTPATH_OPT" && ! -z "$vhostname" && -f "$SSLVHOST_CONFIG" && "$VHOST_ALREADYSET" != 'y' ]]; then
    check_dns "$vhostname"
    if [[ "$TOPLEVEL" = [yY] ]]; then
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
        # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
        # duplicate and order a new cert at its next renew
        [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
      else
        DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
      fi
    else
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
      else
        DOMAINOPT="-d ${vhostname}"
      fi
    fi
    if [[ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
      # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
      # inline in vhost, need to move them to their own include file for acmetool.sh at
      # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
      convert_crtkeyinc || return 1
    fi
    # do not modify existing nginx vhosts for reissue-only options
    # sed -i "s|server_name .*|server_name $DOMAIN_LISTNGX;|" "$SSLVHOST_CONFIG"
    echo "grep 'root' $SSLVHOST_CONFIG"
    grep 'root' "$SSLVHOST_CONFIG"
    /usr/bin/ngxreload >/dev/null 2>&1
    echo
    echo "-----------------------------------------------------------"
    echo "reissue & install letsencrypt ssl certificate for $vhostname"
    echo "-----------------------------------------------------------"
    echo ""$ACMEBINARY" --force --createDomainKey $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT""
    "$ACMEBINARY" --force --createDomainKey $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT"
    # if the option flag = live is not passed on command line, the issuance uses the
    # staging test ssl certificates
    echo "testcert value = $testcert"
    if [[ "$testcert" = 'live' ]]; then
     echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [[ "$DUALCERTS" != [yY] && -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # if [[ "$DUALCERTS" != [yY] && -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]]; then
        #     if [[ "$KEYLENGTH" = '2048' ]]; then
        #       sed -i "s|#ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.cer|ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme.cer|" "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf"
        #     fi
        #     if [[ "$KEYLENGTH" = 'ec-384' ]]; then
        #       sed -i "s|#ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.cer|ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme-ecc.cer|" "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf"
        #     fi
        # fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
      fi
    else
     testcert_dual=y
     echo ""$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      if [[ "$LECHECK" = '0' ]]; then
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo ""$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
      fi
    fi
    # LECHECK=$?
    echo "LECHECK = $LECHECK"
    if [[ "$LECHECK" = '0' ]]; then
    echo
    echo "-----------------------------------------------------------"
    echo "install cert"
    echo "-----------------------------------------------------------"
    # ensure directory exists before installing and copying ssl cert files
    # to /usr/local/nginx/conf/ssl/${vhostname}
    if [ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" ]; then
      mkdir -p "/usr/local/nginx/conf/ssl/${vhostname}"
    fi
    echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}"
    "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG} || INSTALL_RC=$?
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" ]; then
      chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
    fi
    acme_crtkeyinc_switch || DUALINC_RC=$?
    # dual cert routine start
    if [[ "$DUALCERTS" = [yY] && "$DUAL_LECHECK" -eq '0' ]]; then
            echo
            echo "install 2nd SSL cert issued for dual ssl cert config"
            echo
      echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL}"
      "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL} || INSTALL_RC=$?
      if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" ]; then
        chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key"
      fi
      # a failed install does not switch to the dual SSL include: it would
      # point nginx at a missing or stale cert and fail its next reload
      if [[ "$INSTALL_RC" != '0' ]]; then
        echo "failed: acme.sh --installcert exited $INSTALL_RC, the dual SSL include was not switched"
      elif [[ "$testcert_dual" = [yY] ]]; then
        convert_dualcrtkeyinctest || DUALINC_RC=$?
      else
        convert_dualcrtkeyinclive || DUALINC_RC=$?
      fi
    fi
    # dual cert routine end
    # allow it to be repopulated each time with $vhostname
    # rm -rf "${ACMECERTHOME}reload.sh"
    echo
    if acme_order_report; then
      pushover_alert $vhostname
    fi
    backup_acme $vhostname
    echo
    echo "openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer""
    openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
    listlogs
    echo
    elif [[ "$LECHECK" = '1' ]]; then
      listlogs
      echo
    elif [[ "$LECHECK" = '2' ]]; then
      echo
      echo "reissue / renewal skipped as ssl cert still valid"
      listlogs
      echo
    fi  # reloadcmd_setup
  fi
  [[ "$INSTALL_RC" = '0' ]] || return "$INSTALL_RC"
  [[ "$DUALINC_RC" = '0' ]] || return "$DUALINC_RC"
  [[ "${LECHECK:-0}" = [02] && "${DUAL_LECHECK:-0}" = [02] ]] || return 1
}

renew_acme() {
  local INSTALL_RC=0 DUALINC_RC=0
  check_acmeinstall
  # split domains for SAN SSL certs
  split_domains "$vhostname"
  acme_renew_vhost_check "$vhostname" || return 1
  acme_keylength_existing
  # a name an ECDSA 256 cert lacks needs a reissue (acme_ec256_handoff)
  if [[ "$ake_ec256_added" ]]; then
    return "$ake_ec256_rc"
  fi
  if [[ "$vhostname" != "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${vhostname}.ssl.conf"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${SSLVHOST_CONFIGFILENAME}"
    WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    LE_WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    VHOST_ALREADYSET='n'
  elif [[ "$vhostname" = "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${MAIN_HOSTNAMEVHOSTSSLFILE}"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${MAIN_HOSTNAMEVHOSTSSLFILE}"
    WEBROOTPATH_OPT="/usr/local/nginx/html"
    LE_WEBROOTPATH_OPT="/usr/local/nginx/html"
    if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
      echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
      VHOST_ALREADYSET='y'
    fi
  fi

  # before anything edits the vhosts
  acme_vhost_backup || return 1

  if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]]; then
    WEBROOTPATH_VAR=""
    WEBROOTPATH_VARDUAL=""
  else
    # the method saved in each order (acme_renew_method), else the default web root
    WEBROOTPATH_VAR="${ake_method:- -w ${LE_WEBROOTPATH_OPT}}"
    WEBROOTPATH_VARDUAL="${ake_methoddual:- -w ${LE_WEBROOTPATH_OPT}}"
  fi

  # if webroot path directory does not exists 
  # + ssl vhost file does not exist
  if [[ ! -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + no ssl_certificate line exists in the non-https vhost file
  elif [[ -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" != '0' ]]; then
    sslopts_check
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificates line exists in non-https vhost file
  elif [[ -d "$WEBROOTPATH_OPT" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" = '0' ]] && [[ ! -f "$SSLVHOST_CONFIG" ]]; then
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
    mv "$SSLVHOST_CONFIG" "${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
    SSLVHOST_CONFIG="${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
  fi

  # if webroot path directory exists 
  # + vhostname value exists 
  # + ssl vhost file exists 
  # + not main hostname VHOST_ALREADYSET
  if [[ -d "$WEBROOTPATH_OPT" && ! -z "$vhostname" && -f "$SSLVHOST_CONFIG" && "$VHOST_ALREADYSET" != 'y' ]]; then
    check_dns "$vhostname"
    if [[ "$TOPLEVEL" = [yY] ]]; then
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
        # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
        # duplicate and order a new cert at its next renew
        [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
      else
        DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
      fi
    else
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
      else
        DOMAINOPT="-d ${vhostname}"
      fi
    fi
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplived' || "$testcert" = 'wptestd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https wp || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi        
      fi
    fi
    if [[ "$testcert" != 'lived' || "$testcert" != 'd' || "$testcert" != 'wplived' || "$testcert" != 'wpd' ]]; then
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
        acme_vhost_names "/usr/local/nginx/conf/conf.d/$vhostname.conf" || return 1
        echo "grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf""
        grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf"
      fi
      if [[ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
        # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
        # inline in vhost, need to move them to their own include file for acmetool.sh at
        # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
        convert_crtkeyinc || return 1
      fi
    fi
    acme_vhost_names || return 1
    echo "grep 'root' $SSLVHOST_CONFIG"
    grep 'root' "$SSLVHOST_CONFIG"
    /usr/bin/ngxreload >/dev/null 2>&1
    if [[ "$ake_ec256_skip" = 'y' && "$DUALCERTS" != [yY] ]]; then
      # acme.sh renews the ec-256 cert itself (acme_ec256_handoff)
      return "$ake_ec256_rc"
    fi
    echo
    echo "-----------------------------------------------------------"
    echo "renew & install letsencrypt ssl certificate for $vhostname"
    echo "-----------------------------------------------------------"
    # if the option flag = live is not passed on command line, the issuance uses the
    # staging test ssl certificates
    echo "testcert value = $testcert"
    if [[ "$testcert" = 'live' || "$testcert" = 'lived' || "$testcert" != 'd' ]] && [[ "$testcert" != 'wplive' && "$testcert" != 'wplived' && "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ ! -z "$testcert" ]]; then
     echo "${ACMEBINARY}${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] && "$ake_ec256_skip" = 'y' ]]; then
          # the ec-256 ECDSA cert is left to acme.sh (acme_ec256_handoff)
          DUAL_LECHECK='2'
        elif [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VARDUAL} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VARDUAL} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplive' || "$testcert" = 'wplived' || "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ "$testcert" != 'd' ]] && [[ ! -z "$testcert" ]]; then
      echo "wp routine detected use reissue instead via --force"
     echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] && "$ake_ec256_skip" = 'y' ]]; then
          # the ec-256 ECDSA cert is left to acme.sh (acme_ec256_handoff)
          DUAL_LECHECK='2'
        elif [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VARDUAL} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VARDUAL} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    else
     testcert_dual=y
     echo "${ACMEBINARY}${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VAR} -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VAR} -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      if [[ "$LECHECK" = '0' ]]; then
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] && "$ake_ec256_skip" = 'y' ]]; then
          # the ec-256 ECDSA cert is left to acme.sh (acme_ec256_handoff)
          DUAL_LECHECK='2'
        elif [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\"${WEBROOTPATH_VARDUAL} -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname"${WEBROOTPATH_VARDUAL} -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'wptestd' || "$testcert" = 'd' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    fi
    # LECHECK=$?
    echo "LECHECK = $LECHECK"
    if [[ "$LECHECK" = '0' ]]; then
    echo
    echo "-----------------------------------------------------------"
    echo "install cert"
    echo "-----------------------------------------------------------"
    # ensure directory exists before installing and copying ssl cert files
    # to /usr/local/nginx/conf/ssl/${vhostname}
    if [ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" ]; then
      mkdir -p "/usr/local/nginx/conf/ssl/${vhostname}"
    fi
    echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}"
    "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG} || INSTALL_RC=$?
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" ]; then
      chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
    fi
    acme_crtkeyinc_switch || DUALINC_RC=$?
    # dual cert routine start
    if [[ "$DUALCERTS" = [yY] && "$DUAL_LECHECK" -eq '0' ]]; then
            echo
            echo "install 2nd SSL cert issued for dual ssl cert config"
            echo
      echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL}"
      "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL} || INSTALL_RC=$?
      if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" ]; then
        chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key"
      fi
      # a failed install does not switch to the dual SSL include: it would
      # point nginx at a missing or stale cert and fail its next reload
      if [[ "$INSTALL_RC" != '0' ]]; then
        echo "failed: acme.sh --installcert exited $INSTALL_RC, the dual SSL include was not switched"
      elif [[ "$testcert_dual" = [yY] ]]; then
        convert_dualcrtkeyinctest || DUALINC_RC=$?
      else
        convert_dualcrtkeyinclive || DUALINC_RC=$?
      fi
    fi
    # dual cert routine end
    # allow it to be repopulated each time with $vhostname
    # rm -rf "${ACMECERTHOME}reload.sh"
    echo
    if acme_order_report "$ake_ec256_rc"; then
      pushover_alert $vhostname
    fi
    backup_acme $vhostname
    echo
    echo "openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer""
    openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
    listlogs
    echo
    elif [[ "$LECHECK" = '1' ]]; then
      listlogs
      echo
    elif [[ "$LECHECK" = '2' ]]; then
      echo
      echo "renewal skipped as ssl cert still valid"
      listlogs
      echo
    fi  # reloadcmd_setup
  fi
  [[ "$ake_ec256_rc" = '0' ]] || return "$ake_ec256_rc"
  [[ "$INSTALL_RC" = '0' ]] || return "$INSTALL_RC"
  [[ "$DUALINC_RC" = '0' ]] || return "$DUALINC_RC"
  [[ "${LECHECK:-0}" = [02] && "${DUAL_LECHECK:-0}" = [02] ]] || return 1
}

#####################
# custom webrooot

#####################
webroot_issueacme() {
  local INSTALL_RC=0 DUALINC_RC=0
  check_acmeinstall
  # split domains for SAN SSL certs
  split_domains "$vhostname"
  CUSTOM_WEBROOT="$customwebroot"
  detectcustom_webroot $CUSTOM_WEBROOT $vhostname
  if [[ "$vhostname" != "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${vhostname}.ssl.conf"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${SSLVHOST_CONFIGFILENAME}"
    WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    LE_WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    VHOST_ALREADYSET='n'
  elif [[ "$vhostname" = "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${MAIN_HOSTNAMEVHOSTSSLFILE}"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${MAIN_HOSTNAMEVHOSTSSLFILE}"
    WEBROOTPATH_OPT="/usr/local/nginx/html"
    LE_WEBROOTPATH_OPT="/usr/local/nginx/html"
    if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
      echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
      VHOST_ALREADYSET='y'
    fi
  fi

  # before anything edits the vhosts
  acme_vhost_backup || return 1

  if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]]; then
    WEBROOTPATH_VAR=""
  else
    WEBROOTPATH_VAR=" -w ${LE_WEBROOTPATH_OPT}"
  fi
  
  # if webroot path directory does not exists 
  # + ssl vhost file does not exist
  if [[ ! -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  elif [[ -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificate line does not exist in non-https vhost
  elif [[ -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" != '0' ]]; then
    sslopts_check
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificate line exists in non-https vhost
  elif [[ -d "$CUSTOM_WEBROOT" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" = '0' ]] && [[ ! -f "$SSLVHOST_CONFIG" ]]; then
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
    mv "$SSLVHOST_CONFIG" "${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
    SSLVHOST_CONFIG="${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
  fi

  if [ ! -d "$WEBROOTPATH" ]; then
    echo "mkdir -p $WEBROOTPATH"
    mkdir -p "$WEBROOTPATH"
    chown -R nginx:nginx $WEBROOTPATH
    echo "\cp -Raf "/home/nginx/domains/${vhostname}/public/"* $WEBROOTPATH"
    \cp -Raf "/home/nginx/domains/${vhostname}/public/"* "$WEBROOTPATH"
  elif [[ -d "WEBROOTPATH" ]]; then
    echo "$WEBROOTPATH already exists"
    echo "ls -lah $WEBROOTPATH"
    ls -lah "$WEBROOTPATH"
    if [ -z "$(ls "$WEBROOTPATH")" ]; then
      echo "\cp -Raf "/home/nginx/domains/${vhostname}/public/"* $WEBROOTPATH"
      \cp -Raf "/home/nginx/domains/${vhostname}/public/"* "$WEBROOTPATH"
    fi
  fi

  if [[ "$CUSTOM_WEBROOT" ]]; then
    # if using custom webroot need to adjust web root in both ssl and non-ssl vhost files
    if [ -f "$SSLVHOST_CONFIG" ]; then
      echo "adjusting $SSLVHOST_CONFIG"
      echo "change web root: "
      echo "from: $CURRENT_WEBROOT"
      echo "to: $WEBROOTPATH"
      acme_vhost_root "$SSLVHOST_CONFIG" || return 1
    fi
    # if using custom webroot need to adjust web root in both ssl and non-ssl vhost files
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.conf" ]; then
      echo
      echo "adjusting /usr/local/nginx/conf/conf.d/${vhostname}.conf"
      echo "change web root: "
      echo "from: $CURRENT_WEBROOT"
      echo "to: $WEBROOTPATH"
      acme_vhost_root "/usr/local/nginx/conf/conf.d/${vhostname}.conf" || return 1
      echo
    fi
  fi

  if [[ -d "$CUSTOM_WEBROOT" && ! -z "$vhostname" && -f "$SSLVHOST_CONFIG" && "$VHOST_ALREADYSET" != 'y' ]]; then
    check_dns "$vhostname"
    if [[ "$TOPLEVEL" = [yY] ]]; then
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
        # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
        # duplicate and order a new cert at its next renew
        [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
      else
        DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
      fi
    else
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
      else
        DOMAINOPT="-d ${vhostname}"
      fi
    fi
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplived' || "$testcert" = 'wptestd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https wp || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi        
      fi
    fi
    if [[ "$testcert" != 'lived' || "$testcert" != 'd' || "$testcert" != 'wplived' || "$testcert" != 'wpd' ]]; then
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
        acme_vhost_names "/usr/local/nginx/conf/conf.d/$vhostname.conf" || return 1
        echo "grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf""
        grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf"
      fi
      if [[ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
        # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
        # inline in vhost, need to move them to their own include file for acmetool.sh at
        # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
        convert_crtkeyinc || return 1
      fi
    fi
    acme_vhost_names || return 1
    echo "grep 'root' $SSLVHOST_CONFIG"
    grep 'root' "$SSLVHOST_CONFIG"
    /usr/bin/ngxreload >/dev/null 2>&1
    echo
    echo "-----------------------------------------------------------"
    echo "issue & install letsencrypt ssl certificate for $vhostname"
    echo "-----------------------------------------------------------"
    # if the option flag = live is not passed on command line, the issuance uses the
    # staging test ssl certificates
    echo "testcert value = $testcert"
    if [[ "$testcert" = 'live' || "$testcert" = 'lived' || "$testcert" != 'd' ]] && [[ "$testcert" != 'wplive' && "$testcert" != 'wplived' && "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ ! -z "$testcert" ]]; then
      echo "${ACMEBINARY}${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplive' || "$testcert" = 'wplived' || "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ "$testcert" != 'd' ]] && [[ ! -z "$testcert" ]]; then
       echo "wp routine detected use reissue instead via --force"
      echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    else
      testcert_dual=y
      echo "${ACMEBINARY}${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      if [[ "$LECHECK" = '0' ]]; then
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\" -w \"$CUSTOM_WEBROOT\" -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'wptestd' || "$testcert" = 'd' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    fi
    # LECHECK=$?
    echo "LECHECK = $LECHECK"
    if [[ "$LECHECK" = '0' ]]; then
    echo
    echo "-----------------------------------------------------------"
    echo "install cert"
    echo "-----------------------------------------------------------"
    # ensure directory exists before installing and copying ssl cert files
    # to /usr/local/nginx/conf/ssl/${vhostname}
    if [ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" ]; then
      mkdir -p "/usr/local/nginx/conf/ssl/${vhostname}"
    fi
    echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}"
    "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG} || INSTALL_RC=$?
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" ]; then
      chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
    fi
    acme_crtkeyinc_switch || DUALINC_RC=$?
    if [ -f "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log" ]; then
      echo "rm -rf ${ACMECERTHOME}/${vhostname}" >> "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log"
      echo "rm -rf ${ACMECERTHOME}/${vhostname}_ecc" >> "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log"
    fi
    # dual cert routine start
    if [[ "$DUALCERTS" = [yY] && "$DUAL_LECHECK" -eq '0' ]]; then
            echo
            echo "install 2nd SSL cert issued for dual ssl cert config"
            echo
      echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL}"
      "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL} || INSTALL_RC=$?
      if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" ]; then
        chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key"
      fi
      # a failed install does not switch to the dual SSL include: it would
      # point nginx at a missing or stale cert and fail its next reload
      if [[ "$INSTALL_RC" != '0' ]]; then
        echo "failed: acme.sh --installcert exited $INSTALL_RC, the dual SSL include was not switched"
      elif [[ "$testcert_dual" = [yY] ]]; then
        convert_dualcrtkeyinctest || DUALINC_RC=$?
      else
        convert_dualcrtkeyinclive || DUALINC_RC=$?
      fi
    fi
    # dual cert routine end
    # allow it to be repopulated each time with $vhostname
    # rm -rf "${ACMECERTHOME}reload.sh"
    echo
    if acme_order_report; then
      pushover_alert $vhostname
    fi
    backup_acme $vhostname
    echo
    echo "openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer""
    openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
    listlogs
    echo
    elif [[ "$LECHECK" = '1' ]]; then
      listlogs
      echo
    elif [[ "$LECHECK" = '2' ]]; then
      echo
      echo "issue skipped as ssl cert still valid"
      listlogs
      echo
    fi  # reloadcmd_setup
  fi
  [[ "$INSTALL_RC" = '0' ]] || return "$INSTALL_RC"
  [[ "$DUALINC_RC" = '0' ]] || return "$DUALINC_RC"
  [[ "${LECHECK:-0}" = [02] && "${DUAL_LECHECK:-0}" = [02] ]] || return 1
}

#####################
webroot_reissueacme() {
  local INSTALL_RC=0 DUALINC_RC=0
  check_acmeinstall
  # split domains for SAN SSL certs
  split_domains "$vhostname"
  CUSTOM_WEBROOT="$customwebroot"
  detectcustom_webroot $CUSTOM_WEBROOT $vhostname
  if [[ "$vhostname" != "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${vhostname}.ssl.conf"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${SSLVHOST_CONFIGFILENAME}"
    WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    LE_WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    VHOST_ALREADYSET='n'
  elif [[ "$vhostname" = "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${MAIN_HOSTNAMEVHOSTSSLFILE}"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${MAIN_HOSTNAMEVHOSTSSLFILE}"
    WEBROOTPATH_OPT="/usr/local/nginx/html"
    LE_WEBROOTPATH_OPT="/usr/local/nginx/html"
    if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
      echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
      VHOST_ALREADYSET='y'
    fi
  fi

  # before anything edits the vhosts
  acme_vhost_backup || return 1

  if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]]; then
    WEBROOTPATH_VAR=""
  else
    WEBROOTPATH_VAR=" -w ${LE_WEBROOTPATH_OPT}"
  fi
  
  # if webroot path directory does not exists 
  # + ssl vhost file does not exist
  if [[ ! -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  elif [[ -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificate line does not exist in non-https vhost
  elif [[ -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" != '0' ]]; then
    sslopts_check
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificate line exists in non-https vhost
  elif [[ -d "$CUSTOM_WEBROOT" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" = '0' ]] && [[ ! -f "$SSLVHOST_CONFIG" ]]; then
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
    mv "$SSLVHOST_CONFIG" "${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
    SSLVHOST_CONFIG="${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
  fi

  if [ ! -d "$WEBROOTPATH" ]; then
    echo "mkdir -p $WEBROOTPATH"
    mkdir -p "$WEBROOTPATH"
    chown -R nginx:nginx $WEBROOTPATH
    echo "\cp -Raf "/home/nginx/domains/${vhostname}/public/"* $WEBROOTPATH"
    \cp -Raf "/home/nginx/domains/${vhostname}/public/"* "$WEBROOTPATH"
  elif [[ -d "WEBROOTPATH" ]]; then
    echo "$WEBROOTPATH already exists"
    echo "ls -lah $WEBROOTPATH"
    ls -lah "$WEBROOTPATH"
    if [ -z "$(ls "$WEBROOTPATH")" ]; then
      echo "\cp -Raf "/home/nginx/domains/${vhostname}/public/"* $WEBROOTPATH"
      \cp -Raf "/home/nginx/domains/${vhostname}/public/"* "$WEBROOTPATH"
    fi
  fi

  if [[ "$CUSTOM_WEBROOT" ]]; then
    # if using custom webroot need to adjust web root in both ssl and non-ssl vhost files
    if [ -f "$SSLVHOST_CONFIG" ]; then
      echo "adjusting $SSLVHOST_CONFIG"
      echo "change web root: "
      echo "from: $CURRENT_WEBROOT"
      echo "to: $WEBROOTPATH"
      acme_vhost_root "$SSLVHOST_CONFIG" || return 1
    fi
    # if using custom webroot need to adjust web root in both ssl and non-ssl vhost files
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.conf" ]; then
      echo
      echo "adjusting /usr/local/nginx/conf/conf.d/${vhostname}.conf"
      echo "change web root: "
      echo "from: $CURRENT_WEBROOT"
      echo "to: $WEBROOTPATH"
      acme_vhost_root "/usr/local/nginx/conf/conf.d/${vhostname}.conf" || return 1
      echo
    fi
  fi

  if [[ -d "$CUSTOM_WEBROOT" && ! -z "$vhostname" && -f "$SSLVHOST_CONFIG" && "$VHOST_ALREADYSET" != 'y' ]]; then
    check_dns "$vhostname"
    if [[ "$TOPLEVEL" = [yY] ]]; then
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
        # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
        # duplicate and order a new cert at its next renew
        [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
      else
        DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
      fi
    else
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
      else
        DOMAINOPT="-d ${vhostname}"
      fi
    fi
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplived' || "$testcert" = 'wptestd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https wp || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi        
      fi
    fi
    if [[ "$testcert" != 'lived' || "$testcert" != 'd' || "$testcert" != 'wplived' || "$testcert" != 'wpd' ]]; then
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
        acme_vhost_names "/usr/local/nginx/conf/conf.d/$vhostname.conf" || return 1
        echo "grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf""
        grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf"
      fi
      if [[ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
        # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
        # inline in vhost, need to move them to their own include file for acmetool.sh at
        # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
        convert_crtkeyinc || return 1
      fi
    fi
    acme_vhost_names || return 1
    echo "grep 'root' $SSLVHOST_CONFIG"
    grep 'root' "$SSLVHOST_CONFIG"
    /usr/bin/ngxreload >/dev/null 2>&1
    echo
    echo "-----------------------------------------------------------"
    echo "reissue & install letsencrypt ssl certificate for $vhostname"
    echo "-----------------------------------------------------------"
    echo ""$ACMEBINARY" --force --createDomainKey $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT""
    "$ACMEBINARY" --force --createDomainKey $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT"
    # if the option flag = live is not passed on command line, the issuance uses the
    # staging test ssl certificates
    echo "testcert value = $testcert"
    if [[ "$testcert" = 'live' || "$testcert" = 'lived' || "$testcert" = 'wplive' || "$testcert" = 'wplived' ]]; then
      echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    else
      testcert_dual=y
      echo ""$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      if [[ "$LECHECK" = '0' ]]; then
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo ""$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY" --force${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'wptestd' || "$testcert" = 'd' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    fi
    # LECHECK=$?
    echo "LECHECK = $LECHECK"
    if [[ "$LECHECK" = '0' ]]; then
    echo
    echo "-----------------------------------------------------------"
    echo "install cert"
    echo "-----------------------------------------------------------"
    # ensure directory exists before installing and copying ssl cert files
    # to /usr/local/nginx/conf/ssl/${vhostname}
    if [ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" ]; then
      mkdir -p "/usr/local/nginx/conf/ssl/${vhostname}"
    fi
    echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}"
    "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG} || INSTALL_RC=$?
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" ]; then
      chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
    fi
    acme_crtkeyinc_switch || DUALINC_RC=$?
    # dual cert routine start
    if [[ "$DUALCERTS" = [yY] && "$DUAL_LECHECK" -eq '0' ]]; then
            echo
            echo "install 2nd SSL cert issued for dual ssl cert config"
            echo
      echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL}"
      "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL} || INSTALL_RC=$?
      if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" ]; then
        chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key"
      fi
      # a failed install does not switch to the dual SSL include: it would
      # point nginx at a missing or stale cert and fail its next reload
      if [[ "$INSTALL_RC" != '0' ]]; then
        echo "failed: acme.sh --installcert exited $INSTALL_RC, the dual SSL include was not switched"
      elif [[ "$testcert_dual" = [yY] ]]; then
        convert_dualcrtkeyinctest || DUALINC_RC=$?
      else
        convert_dualcrtkeyinclive || DUALINC_RC=$?
      fi
    fi
    # dual cert routine end
    # allow it to be repopulated each time with $vhostname
    # rm -rf "${ACMECERTHOME}reload.sh"
    echo
    if acme_order_report; then
      pushover_alert $vhostname
    fi
    backup_acme $vhostname
    echo
    echo "openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer""
    openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
    listlogs
    echo
    elif [[ "$LECHECK" = '1' ]]; then
      listlogs
      echo
    elif [[ "$LECHECK" = '2' ]]; then
      echo
      echo "reissue / renewal skipped as ssl cert still valid"
      listlogs
      echo
    fi  # reloadcmd_setup
  fi
  [[ "$INSTALL_RC" = '0' ]] || return "$INSTALL_RC"
  [[ "$DUALINC_RC" = '0' ]] || return "$DUALINC_RC"
  [[ "${LECHECK:-0}" = [02] && "${DUAL_LECHECK:-0}" = [02] ]] || return 1
}

webroot_renewacme() {
  local INSTALL_RC=0 DUALINC_RC=0
  check_acmeinstall
  # split domains for SAN SSL certs
  split_domains "$vhostname"
  acme_renew_vhost_check "$vhostname" || return 1
  acme_keylength_existing
  # a name an ECDSA 256 cert lacks needs a reissue (acme_ec256_handoff)
  if [[ "$ake_ec256_added" ]]; then
    return "$ake_ec256_rc"
  fi
  CUSTOM_WEBROOT="$customwebroot"
  detectcustom_webroot $CUSTOM_WEBROOT $vhostname
  if [[ "$vhostname" != "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${vhostname}.ssl.conf"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${SSLVHOST_CONFIGFILENAME}"
    WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    LE_WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    VHOST_ALREADYSET='n'
  elif [[ "$vhostname" = "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${MAIN_HOSTNAMEVHOSTSSLFILE}"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${MAIN_HOSTNAMEVHOSTSSLFILE}"
    WEBROOTPATH_OPT="/usr/local/nginx/html"
    LE_WEBROOTPATH_OPT="/usr/local/nginx/html"
    if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
      echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
      VHOST_ALREADYSET='y'
    fi
  fi

  # before anything edits the vhosts
  acme_vhost_backup || return 1

  if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]]; then
    WEBROOTPATH_VAR=""
  else
    WEBROOTPATH_VAR=" -w ${LE_WEBROOTPATH_OPT}"
  fi
  
  # if webroot path directory does not exists 
  # + ssl vhost file does not exist
  if [[ ! -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  elif [[ -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]]; then
    echo
    echo "${vhostname} ${FTPVHOST_LABEL}"
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      vhostsetup "${vhostname}" https
    else
      vhostsetup "${vhostname}"
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificate line does not exist in non-https vhost
  elif [[ -d "$CUSTOM_WEBROOT" && ! -f "$SSLVHOST_CONFIG" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" != '0' ]]; then
    sslopts_check
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
  # if webroot path directory exists
  # + ssl vhost file does not exist
  # + ssl_certificate line exists in non-https vhost
  elif [[ -d "$CUSTOM_WEBROOT" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" = '0' ]] && [[ ! -f "$SSLVHOST_CONFIG" ]]; then
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      sslvhostsetup https || return 1
    else
      sslvhostsetup || return 1
    fi
    mv "$SSLVHOST_CONFIG" "${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
    SSLVHOST_CONFIG="${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
  fi

  if [ ! -d "$WEBROOTPATH" ]; then
    echo "mkdir -p $WEBROOTPATH"
    mkdir -p "$WEBROOTPATH"
    chown -R nginx:nginx $WEBROOTPATH
    echo "\cp -Raf "/home/nginx/domains/${vhostname}/public/"* $WEBROOTPATH"
    \cp -Raf "/home/nginx/domains/${vhostname}/public/"* "$WEBROOTPATH"
  elif [[ -d "WEBROOTPATH" ]]; then
    echo "$WEBROOTPATH already exists"
    echo "ls -lah $WEBROOTPATH"
    ls -lah "$WEBROOTPATH"
    if [ -z "$(ls "$WEBROOTPATH")" ]; then
      echo "\cp -Raf "/home/nginx/domains/${vhostname}/public/"* $WEBROOTPATH"
      \cp -Raf "/home/nginx/domains/${vhostname}/public/"* "$WEBROOTPATH"
    fi
  fi

  if [[ "$CUSTOM_WEBROOT" ]]; then
    # if using custom webroot need to adjust web root in both ssl and non-ssl vhost files
    if [ -f "$SSLVHOST_CONFIG" ]; then
      echo "adjusting $SSLVHOST_CONFIG"
      echo "change web root: "
      echo "from: $CURRENT_WEBROOT"
      echo "to: $WEBROOTPATH"
      acme_vhost_root "$SSLVHOST_CONFIG" || return 1
    fi
    # if using custom webroot need to adjust web root in both ssl and non-ssl vhost files
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.conf" ]; then
      echo
      echo "adjusting /usr/local/nginx/conf/conf.d/${vhostname}.conf"
      echo "change web root: "
      echo "from: $CURRENT_WEBROOT"
      echo "to: $WEBROOTPATH"
      acme_vhost_root "/usr/local/nginx/conf/conf.d/${vhostname}.conf" || return 1
      echo
    fi
  fi

  if [[ -d "$CUSTOM_WEBROOT" && ! -z "$vhostname" && -f "$SSLVHOST_CONFIG" && "$VHOST_ALREADYSET" != 'y' ]]; then
    check_dns "$vhostname"
    if [[ "$TOPLEVEL" = [yY] ]]; then
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
        # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
        # duplicate and order a new cert at its next renew
        [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
      else
        DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
      fi
    else
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
      else
        DOMAINOPT="-d ${vhostname}"
      fi
    fi
    if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplived' || "$testcert" = 'wptestd' ]]; then
      # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
      # and remove the non-https vhostname.conf file
      echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
      cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
      #rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
      # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
        # sslvhostsetup https $vhostname
        sslopts_check
        sslvhostsetup https wp || return 1
        if [[ "$(grep '^#x#   return 302' "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf")" ]]; then
          switch_httpsdefault || return 1
        fi        
      fi
    fi
    if [[ "$testcert" != 'lived' || "$testcert" != 'd' || "$testcert" != 'wplived' || "$testcert" != 'wpd' ]]; then
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
        acme_vhost_names "/usr/local/nginx/conf/conf.d/$vhostname.conf" || return 1
        echo "grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf""
        grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf"
      fi
      if [[ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
        # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
        # inline in vhost, need to move them to their own include file for acmetool.sh at
        # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
        convert_crtkeyinc || return 1
      fi
    fi
    acme_vhost_names || return 1
    echo "grep 'root' $SSLVHOST_CONFIG"
    grep 'root' "$SSLVHOST_CONFIG"
    /usr/bin/ngxreload >/dev/null 2>&1
    if [[ "$ake_ec256_skip" = 'y' && "$DUALCERTS" != [yY] ]]; then
      # acme.sh renews the ec-256 cert itself (acme_ec256_handoff)
      return "$ake_ec256_rc"
    fi
    echo
    echo "-----------------------------------------------------------"
    echo "renew & install letsencrypt ssl certificate for $vhostname"
    echo "-----------------------------------------------------------"
    # if the option flag = live is not passed on command line, the issuance uses the
    # staging test ssl certificates
    echo "testcert value = $testcert"
    if [[ "$testcert" = 'live' || "$testcert" = 'lived' || "$testcert" != 'd' ]] && [[ "$testcert" != 'wplive' && "$testcert" != 'wplived' && "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ ! -z "$testcert" ]]; then
      echo "${ACMEBINARY}${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] && "$ake_ec256_skip" = 'y' ]]; then
          # the ec-256 ECDSA cert is left to acme.sh (acme_ec256_handoff)
          DUAL_LECHECK='2'
        elif [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT}${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    elif [[ "$testcert" = 'wplive' || "$testcert" = 'wplived' || "$testcert" != 'wptestd' ]] && [[ "$testcert" != 'wptest' ]] && [[ "$testcert" != 'd' ]] && [[ ! -z "$testcert" ]]; then
       echo "wp routine detected use reissue instead via --force"
      echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      # only enable resolver and ssl_stapling for live ssl certificate deployments
      if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
        sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
        sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
        sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
        if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
          CRTKEYINC_TRUSTED='y'
        fi
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] && "$ake_ec256_skip" = 'y' ]]; then
          # the ec-256 ECDSA cert is left to acme.sh (acme_ec256_handoff)
          DUAL_LECHECK='2'
        elif [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${ACME_APIENDPOINT} --force${ACMEOCSP}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'lived' || "$testcert" = 'wplived' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    else
      testcert_dual=y
      echo "${ACMEBINARY}${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY"${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
      LECHECK=$?
      if [[ "$LECHECK" = '0' ]]; then
        # dual cert routine start
        if [[ "$DUALCERTS" = [yY] && "$ake_ec256_skip" = 'y' ]]; then
          # the ec-256 ECDSA cert is left to acme.sh (acme_ec256_handoff)
          DUAL_LECHECK='2'
        elif [[ "$DUALCERTS" = [yY] ]]; then
            echo
            echo "get 2nd SSL cert issued for dual ssl cert config"
            echo
          echo "${ACMEBINARY}${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook \"/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname\" -w \"$CUSTOM_WEBROOT\" -k \"$KEYLENGTH_DUAL\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
          "$ACMEBINARY"${STAGING_OPT}${DNSAPI_OPT_GLOBAL} --issue $DOMAINOPT --days $RENEWDAYS --pre-hook "/usr/local/src/centminmod/tools/pre-acme-hooks.sh all-check $vhostname" -w "$CUSTOM_WEBROOT" -k "$KEYLENGTH_DUAL" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}
          DUAL_LECHECK=$?
          if [[ "$DUAL_LECHECK" = '0' ]]; then
            echo
            echo "success: 2nd SSL cert issued for dual ssl cert config"
            echo
          elif [[ "$DUAL_LECHECK" = '2' ]]; then
            echo
            echo "skipped: 2nd SSL cert still valid, not renewed"
            echo
          else
            echo
            echo "failed: 2nd SSL cert issuance failed for dual ssl cert config"
            echo
          fi
        fi
        # dual cert routine end
        if [[ "$testcert" = 'wptestd' || "$testcert" = 'd' ]]; then
          echo
          echo "switch to HTTPS default after verification"
          echo
          switch_httpsdefault || return 1
        fi
      fi
    fi
    # LECHECK=$?
    echo "LECHECK = $LECHECK"
    if [[ "$LECHECK" = '0' ]]; then
    echo
    echo "-----------------------------------------------------------"
    echo "install cert"
    echo "-----------------------------------------------------------"
    # ensure directory exists before installing and copying ssl cert files
    # to /usr/local/nginx/conf/ssl/${vhostname}
    if [ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" ]; then
      mkdir -p "/usr/local/nginx/conf/ssl/${vhostname}"
    fi
    echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}"
    "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG} || INSTALL_RC=$?
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" ]; then
      chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
    fi
    acme_crtkeyinc_switch || DUALINC_RC=$?
    # dual cert routine start
    if [[ "$DUALCERTS" = [yY] && "$DUAL_LECHECK" -eq '0' ]]; then
            echo
            echo "install 2nd SSL cert issued for dual ssl cert config"
            echo
      echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL}"
      "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIXDUAL}.key"${ECCFLAG_DUAL} || INSTALL_RC=$?
      if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key" ]; then
        chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIXDUAL}.key"
      fi
      # a failed install does not switch to the dual SSL include: it would
      # point nginx at a missing or stale cert and fail its next reload
      if [[ "$INSTALL_RC" != '0' ]]; then
        echo "failed: acme.sh --installcert exited $INSTALL_RC, the dual SSL include was not switched"
      elif [[ "$testcert_dual" = [yY] ]]; then
        convert_dualcrtkeyinctest || DUALINC_RC=$?
      else
        convert_dualcrtkeyinclive || DUALINC_RC=$?
      fi
    fi
    # dual cert routine end
    # allow it to be repopulated each time with $vhostname
    # rm -rf "${ACMECERTHOME}reload.sh"
    echo
    if acme_order_report "$ake_ec256_rc"; then
      pushover_alert $vhostname
    fi
    backup_acme $vhostname
    echo
    echo "openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer""
    openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
    listlogs
    echo
    elif [[ "$LECHECK" = '1' ]]; then
      listlogs
      echo
    elif [[ "$LECHECK" = '2' ]]; then
      echo
      echo "renewal skipped as ssl cert still valid"
      listlogs
      echo
    fi  # reloadcmd_setup
  fi
  [[ "$ake_ec256_rc" = '0' ]] || return "$ake_ec256_rc"
  [[ "$INSTALL_RC" = '0' ]] || return "$INSTALL_RC"
  [[ "$DUALINC_RC" = '0' ]] || return "$DUALINC_RC"
  [[ "${LECHECK:-0}" = [02] && "${DUAL_LECHECK:-0}" = [02] ]] || return 1
}

#####################
awsissue_acme() {
  echo
}

#####################
awsreissue_acme() {
  echo
}

#####################
awsrenew_acme() {
  echo
}

#####################
enter_domainname() {
  echo
  read -ep "Enter SSL certificate domain name you want without www. prefix host: " input_domain
  echo
}

#####################
enter_webroot() {
  echo
  echo "custom web root should be within /home/nginx/domains/yourdomain.com path"
  echo "i.e. /home/nginx/domains/yourdomain.com/customwebrootpath"
  echo
  read -ep "Enter custom webroot path you want: " input_webroot
  echo
  echo "you entered custom webroot = $input_webroot"
  echo "full path location will be at:"
  echo
  echo " /home/nginx/domains/${input_domain}/${input_webroot}"
  echo
  read -ep "is this path correct ? [y/n]: " webrootpath_correct
  if [[ "$webrootpath_correct" = [yY] ]]; then
    input_webroot="/home/nginx/domains/${input_domain}/${input_webroot}"
    echo "full path location will be at:"
    echo "$input_webroot"
  else
    while [[ "$webrootpath_correct" != [yY] ]]; do
      echo
      echo "custom web root should be within /home/nginx/domains/yourdomain.com path"
      echo "i.e. /home/nginx/domains/yourdomain.com/customwebrootpath"
      echo
      read -ep "Enter custom webroot path you want: " input_webroot
      echo
      echo "you entered custom webroot = $input_webroot"
      echo "full path location will be at:"
      echo
      echo " /home/nginx/domains/${input_domain}/${input_webroot}"
      echo
      read -ep "is this path correct ? [y/n]: " webrootpath_correct
      echo
    done
    if [[ "$webrootpath_correct" = [yY] ]]; then
      input_webroot="/home/nginx/domains/${input_domain}/${input_webroot}"
      echo "full path location will be at:"
      echo "$input_webroot"
    fi
  fi
  echo
}

#####################
issue_acmedns() {
  CERTONLY_DNS=$1
  STAGE_DNS=$2
  check_acmeinstall
  # split domains for SAN SSL certs
  split_domains "$vhostname"
  if [[ "$vhostname" != "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${vhostname}.ssl.conf"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${SSLVHOST_CONFIGFILENAME}"
    WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    LE_WEBROOTPATH_OPT="/home/nginx/domains/${vhostname}/public"
    VHOST_ALREADYSET='n'
  elif [[ "$vhostname" = "$MAIN_HOSTNAME" ]]; then
    SSLVHOST_CONFIGFILENAME="${MAIN_HOSTNAMEVHOSTSSLFILE}"
    SSLVHOST_CONFIG="/usr/local/nginx/conf/conf.d/${MAIN_HOSTNAMEVHOSTSSLFILE}"
    WEBROOTPATH_OPT="/usr/local/nginx/html"
    LE_WEBROOTPATH_OPT="/usr/local/nginx/html"
    if [ -d "/home/nginx/domains/${vhostname}/public" ]; then
      echo "$vhostname setup already at /home/nginx/domains/${vhostname}/public"
      VHOST_ALREADYSET='y'
    fi
  fi

  if [[ "$CF_DNSAPI_GLOBAL" = [yY] ]]; then
    WEBROOTPATH_VAR=""
  else
    WEBROOTPATH_VAR=" -w ${LE_WEBROOTPATH_OPT}"
  fi

  ##########################################
  # DNS mode cert only don't touch nginx vhosts
  # 0
  if [[ "$CERTONLY_DNS" != '1' ]]; then
    # if webroot path directory does not exists 
    # + ssl vhost file does not exist
    if [[ ! -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]]; then
      echo
      echo "${vhostname} ${FTPVHOST_LABEL}"
      if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
        vhostsetup "${vhostname}" https
      else
        vhostsetup "${vhostname}"
      fi
    # if webroot path directory exists
    # + ssl vhost file does not exist
    # + no ssl_certificate line exists in the non-https vhost file
    elif [[ -d "$WEBROOTPATH_OPT" && ! -f "$SSLVHOST_CONFIG" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" != '0' ]]; then
      sslopts_check
      if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
        sslvhostsetup https
      else
        sslvhostsetup
      fi
    # if webroot path directory exists
    # + ssl vhost file does not exist
    # + ssl_certificates line exists in non-https vhost file
    elif [[ -d "$WEBROOTPATH_OPT" ]] && [[ "$(grep -sq ssl_certificate /usr/local/nginx/conf/conf.d/${vhostname}.conf; echo $?)" = '0' ]] && [[ ! -f "$SSLVHOST_CONFIG" ]]; then
      if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
        sslvhostsetup https
      else
        sslvhostsetup
      fi
      mv "$SSLVHOST_CONFIG" "${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
      SSLVHOST_CONFIG="${ACMEBACKUPDIR}/${SSLVHOST_CONFIGFILENAME}-acmebackup-${DT}-disabled"
    fi
  fi # DNS Mode certonly 0
  ############################################
  # DNS mode cert only don't touch nginx vhosts
  # 1
  if [[ "$CERTONLY_DNS" != '1' ]]; then
    # if webroot path directory exists 
    # + vhostname value exists 
    # + ssl vhost file exists 
    # + public webroot path doesn't exist
    if [[ -d "$WEBROOTPATH_OPT" && ! -z "$vhostname" && -f "$SSLVHOST_CONFIG" && "$VHOST_ALREADYSET" != 'y' ]]; then
      check_dns "$vhostname"
      if [[ "$TOPLEVEL" = [yY] ]]; then
        if [[ "$SAN" = '1' ]]; then
          DOMAINOPT="-d $DOMAIN_LIST"
          # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
          # duplicate and order a new cert at its next renew
          [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
        else
          DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
        fi
      else
        if [[ "$SAN" = '1' ]]; then
          DOMAINOPT="-d $DOMAIN_LIST"
        else
          DOMAINOPT="-d ${vhostname}"
        fi
      fi
      if [[ "$testcert" = 'lived' || "$testcert" = 'd' ]]; then
        # if https default via d or lived option, then backup non-https vhostname.conf to backup directory
        # and remove the non-https vhostname.conf file
        echo "backup & remove /usr/local/nginx/conf/conf.d/$vhostname.conf"
        cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-backup-removal-https-default-${DT}" >/dev/null 2>&1
        rm -rf "/usr/local/nginx/conf/conf.d/$vhostname.conf" >/dev/null 2>&1
        # if existing https vhostname.ssl.conf file exists replace it with one with proper http to https redirect
        if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf" ]; then
          # sslvhostsetup https $vhostname
          sslopts_check
          sslvhostsetup https 
        fi
      else
        cp -a "/usr/local/nginx/conf/conf.d/$vhostname.conf" "${ACMEBACKUPDIR}/$vhostname.conf-acmebackup-$DT" >/dev/null 2>&1
      fi
      cp -a "$SSLVHOST_CONFIG" "${ACMEBACKUPDIR}/$SSLVHOST_CONFIGFILENAME-acmebackup-$DT"
      if [[ "$testcert" != 'lived' || "$testcert" != 'd' || "$testcert" != 'wplived' || "$testcert" != 'wpd' ]]; then
        if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
          acme_vhost_names "/usr/local/nginx/conf/conf.d/$vhostname.conf" || return 1
          echo "grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf""
          grep 'root' "/usr/local/nginx/conf/conf.d/$vhostname.conf"
        fi
        # if [[ ! -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" && -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]]; then
        #   # if existing or previous /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf has the ssl cert key and trust files
        #   # inline in vhost, need to move them to their own include file for acmetool.sh at
        #   # /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf
        #   convert_crtkeyinc
        # fi
      fi
      acme_vhost_names || return 1
      echo "grep 'root' $SSLVHOST_CONFIG"
      grep 'root' "$SSLVHOST_CONFIG"
      /usr/bin/ngxreload >/dev/null 2>&1
    fi
  elif [[ "$CERTONLY_DNS" = '1' ]]; then
    check_dns "$vhostname"
    if [[ "$TOPLEVEL" = [yY] ]]; then
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
        # the domain list can already hold www.<vhost>: add it once, as acme.sh would save the
        # duplicate and order a new cert at its next renew
        [[ " $DOMAIN_LIST " = *" www.${vhostname} "* ]] || DOMAINOPT="$DOMAINOPT -d www.${vhostname}"
      else
        DOMAINOPT="-d ${vhostname} -d www.${vhostname}"
      fi
    else
      if [[ "$SAN" = '1' ]]; then
        DOMAINOPT="-d $DOMAIN_LIST"
      else
        DOMAINOPT="-d ${vhostname}"
      fi
    fi
  fi # DNS Mode certonly 1
    echo
    echo "-----------------------------------------------------------"
    echo "[DNS mode] issue & install letsencrypt ssl certificate for $vhostname"
    echo "-----------------------------------------------------------"
    # if CF_DNSAPI enabled for Cloudflare DNS mode, use Cloudflare API for setting
    # up DNS mode validation via TXT DNS record creation
    if [[ "$CF_DNSAPI" = [yY] ]] && [[ ! -z "$CF_KEY" && ! -z "$CF_Email" ]] && [[ -z "$CF_Token" && -z "$CF_Account_ID" ]]; then
      # if global api set and token not set
      export CF_Key="$CF_KEY"
      export CF_Email="$CF_EMAIL"
      DNSAPI_OPT=' dns_cf'
      sed -i "s|^#CF_|CF_|" "$ACMECERTHOME"account.conf
      sed -i "s|CF_Key=\".*|CF_Key=\"$CF_KEY\"|" "$ACMECERTHOME"account.conf
      sed -i "s|CF_Email=\".*|CF_Email=\"$CF_EMAIL\"|" "$ACMECERTHOME"account.conf
    elif [[ "$CF_DNSAPI" = [yY] ]] && [[ ! -z "$CF_Token" && ! -z "$CF_Account_ID" ]] && [[ -z "$CF_KEY" && -z "$CF_Email" ]]; then
      # if token set and global api not set
      export CF_Token="$CF_Token"
      export CF_Account_ID="$CF_Account_ID"
      DNSAPI_OPT=' dns_cf'
      sed -i "s|^#CF_|CF_|" "$ACMECERTHOME"account.conf
      sed -i "s|CF_Token=\".*|CF_Token=\"$CF_Token\"|" "$ACMECERTHOME"account.conf
      sed -i "s|CF_Account_ID=\".*|CF_Account_ID=\"$CF_Account_ID\"|" "$ACMECERTHOME"account.conf
    elif [[ "$CF_DNSAPI" = [yY] ]] && [[ ! -z "$CF_Token" && ! -z "$CF_Account_ID" ]] && [[ ! -z "$CF_KEY" && ! -z "$CF_Email" ]]; then
      # if both global api key and token set, prefer token api method
      export CF_Token="$CF_Token"
      export CF_Account_ID="$CF_Account_ID"
      DNSAPI_OPT=' dns_cf'
      sed -i "s|^#CF_|CF_|" "$ACMECERTHOME"account.conf
      sed -i "s|CF_Token=\".*|CF_Token=\"$CF_Token\"|" "$ACMECERTHOME"account.conf
      sed -i "s|CF_Account_ID=\".*|CF_Account_ID=\"$CF_Account_ID\"|" "$ACMECERTHOME"account.conf
    else
      DNSAPI_OPT=""
    fi
    # if the option flag = live is not passed on command line, the issuance uses the
    # staging test ssl certificates
    echo "testcert value = $testcert"
    if [[ "$CERTONLY_DNS" = '1' && "$STAGE_DNS" = 'live' ]]; then
      DNS_RENEWSTAGEOPT=""
    else
      DNS_RENEWSTAGEOPT=" --staging"
    fi
    if [[ -f "$ACMECERTHOME${vhostname}${ECC_ACMEHOMESUFFIX}/${vhostname}.key" ]]; then
      DNS_ISSUEOPT='--issue --force'
    else
      DNS_ISSUEOPT='--issue --force'
    fi
    if [[ "$testcert" = 'live' ]]; then
     echo ""$ACMEBINARY" ${DNS_ISSUEOPT} --dns${DNSAPI_OPT} $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY" ${DNS_ISSUEOPT} --dns${DNSAPI_OPT} $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN} 2>&1 | tee "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
      LECHECK=${PIPESTATUS[0]}
      ############################################
      # DNS mode cert only don't touch nginx vhosts
      # 2
      if [[ "$CERTONLY_DNS" != '1' ]]; then
        # only enable resolver and ssl_stapling for live ssl certificate deployments
        if [[ -f "$SSLVHOST_CONFIG" && "$LECHECK" = '0' ]]; then
          sed -i "s|#resolver |resolver |" "$SSLVHOST_CONFIG"
          sed -i "s|#resolver_timeout|resolver_timeout|" "$SSLVHOST_CONFIG"
          sed -i "s|#ssl_stapling on|ssl_stapling on|" "$SSLVHOST_CONFIG"
          sed -i "s|#ssl_stapling_verify|ssl_stapling_verify|" "$SSLVHOST_CONFIG"
          sed -i "s|#ssl_trusted_certificate|ssl_trusted_certificate|" "$SSLVHOST_CONFIG"
          if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" ]; then
            crtkeyinc_trusted_on
          fi
        fi
      fi # DNS Mode certonly 2
    elif [[ "$CERTONLY_DNS" = '1' && "$STAGE_DNS" = 'live' ]]; then
     echo ""$ACMEBINARY" ${DNS_ISSUEOPT} --dns${DNSAPI_OPT} $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY" ${DNS_ISSUEOPT} --dns${DNSAPI_OPT} $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN} 2>&1 | tee "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
      LECHECK=${PIPESTATUS[0]}
    else
     echo ""$ACMEBINARY" --staging ${DNS_ISSUEOPT} --dns${DNSAPI_OPT} $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"
      "$ACMEBINARY" --staging ${DNS_ISSUEOPT} --dns${DNSAPI_OPT} $DOMAINOPT -k "$KEYLENGTH" --useragent "$LE_USERAGENT" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN} 2>&1 | tee "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
     LECHECK=${PIPESTATUS[0]}
    fi
    if [[ "$CF_DNSAPI" != [yY] && -z "$CF_KEY" && -z "$CF_Email" ]] || [[ "$CF_DNSAPI" != [yY] && -z "$CF_Token" && -z "$CF_Account_ID" ]]; then
      if [ -f "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log" ]; then
        # echo " Final Step to complete SSL Certificate Issuance" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo " Once DNS updated for $vhostname, run SSH command: " >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "---------------------------------" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "  $ACMEBINARY --force --renew --days $RENEWDAYS${DNS_RENEWSTAGEOPT}${ECCFLAG} $DOMAINOPT" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "---------------------------------" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo " SSL certs will be located : $ACMECERTHOME${vhostname}${ECC_ACMEHOMESUFFIX}" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo " If want to install cert into an **EXISTING** Nginx vhost for ${vhostname}, run SSH command: " >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        # echo "" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "---------------------------------" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
      echo "  "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}. key"${ECCFLAG}" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "---------------------------------" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo " SSL certs will be installed at : /usr/local/nginx/conf/ssl/${vhostname}/" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
      fi
    else
      if [ -f "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log" ]; then
        echo " If want to install cert into Nginx vhost, run SSH command: " >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        # echo "" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "---------------------------------" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
      echo "  "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}. key"${ECCFLAG}" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "---------------------------------" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo " SSL certs will be installed at : /usr/local/nginx/conf/ssl/${vhostname}/" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
      fi
    fi # if CF_DNSAPI enabled can skip this text
      ############################################
      # DNS mode cert only don't touch nginx vhosts
      # 3
      if [[ "$CERTONLY_DNS" != '1' ]]; then
    # LECHECK=$?
    echo "LECHECK = $LECHECK"
    if [[ "$LECHECK" = '0' ]]; then
      acme_crtkeyinc_paths
      grep -E 'ssl_dhparam|ssl_certificate|ssl_certificate_key|ssl_trusted_certificate' "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt.key.conf" | tee /usr/local/nginx/conf/ssl/${vhostname}/acme-vhost-config.txt

    echo
    echo "-----------------------------------------------------------"
    echo "install cert"
    echo "-----------------------------------------------------------"
    # ensure directory exists before installing and copying ssl cert files
    # to /usr/local/nginx/conf/ssl/${vhostname}
    if [ ! -d "/usr/local/nginx/conf/ssl/${vhostname}" ]; then
      mkdir -p "/usr/local/nginx/conf/ssl/${vhostname}"
    fi
    echo ""$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}"
    "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}.key"${ECCFLAG}
    if [ -f "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" ]; then
      chmod 0600 "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key"
    fi
    if [ -f "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log" ]; then
      echo "rm -rf ${ACMECERTHOME}/${vhostname}" >> "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log"
      echo "rm -rf ${ACMECERTHOME}/${vhostname}_ecc" >> "${CENTMINLOGDIR}/centminmod_${DT}_nginx_addvhost_nv-remove-cmds-${vhostname}.log"
    fi
    # allow it to be repopulated each time with $vhostname
    # rm -rf "${ACMECERTHOME}reload.sh"
    echo
    echo "letsencrypt ssl certificate setup completed"
    echo "ssl certs located at: /usr/local/nginx/conf/ssl/${vhostname}"
    pushover_alert $vhostname
    backup_acme $vhostname
    echo
    echo "openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer""
    openssl x509 -noout -text < "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer"
    listlogs
    echo
    elif [[ "$LECHECK" = '1' ]]; then
      listlogs
      echo
    elif [[ "$LECHECK" = '2' ]]; then
      echo
      echo "issue / renewal skipped as ssl cert still valid"
      listlogs
      echo
    fi  # reloadcmd_setup
    elif [[ "$CERTONLY_DNS" = '1' ]]; then
      # acme.sh exits 2 when the cert is not due and 3 when manual DNS mode waits for the TXT records
      if [[ "$LECHECK" != '0' && "$LECHECK" != '2' && "$LECHECK" != '3' ]]; then
        echo
        echo "acme.sh DNS mode certificate issue failed: exited $LECHECK"
        echo "see ${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
      fi
      if [[ "$CF_DNSAPI" != [yY] && -z "$CF_KEY" && -z "$CF_Email" ]] || [[ "$CF_DNSAPI" != [yY] && -z "$CF_Token" && -z "$CF_Account_ID" ]]; then
        echo
        echo "---------------------------------"
        echo " DNS mode requires manual steps below"
        echo "---------------------------------"
        cat "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log" | grep -A30 'Add the following TXT record' | perl -pe 's/\x1b.*?[mGKH]//g' | sed 's/\[[^]]*\]//g' | grep -E -v 'Please be aware that you  prepend|resulting subdomain|and retry again'
        pushover_alert $vhostname dns "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        # backup_acme $vhostname
        echo
        echo
      elif [[ "$CF_DNSAPI" = [yY] && ! -z "$CF_KEY" && ! -z "$CF_Email" ]] || [[ "$CF_DNSAPI" = [yY] && ! -z "$CF_Token" && ! -z "$CF_Account_ID" ]]; then
        echo
        echo "---------------------------------"
        echo " DNS mode via Cloudflare DNS API"
        echo "---------------------------------"
        echo " setup TXT DNS record via Cloudflare API"
        cat "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log" | perl -pe 's/\x1b.*?[mGKH]//g' | sed 's/\[[^]]*\]//g' | grep -A60 'Verify each domain' | sed '/-----BEGIN CERTIFICATE-----/,/-----END CERTIFICATE-----/d'
        echo
        pushover_alert $vhostname dnscf "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo " If want to install cert into Nginx vhost, run SSH command: " >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        # echo "" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "---------------------------------" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "  "$ACMEBINARY" --installcert $DOMAINOPT --certpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-fullchain-acme${ECC_SUFFIX}. key"${ECCFLAG}" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "---------------------------------" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo " SSL certs will be installed at (requires manual configuration in intended Nginx vhost config files community.centminmod.com/posts/35135/): /usr/local/nginx/conf/ssl/${vhostname}/" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
        echo "" >> "${CENTMINLOGDIR}/acme.sh-dnslog-${vhostname}${ECC_SUFFIX}-${DT}.log"
      fi # if CF_DNSAPI enabled can skip this text
    fi # DNS Mode certonly 3
}

#####################
manual_mode() {
  echo
  cecho "---------------------------------------------------------------------------" $boldgreen
  cecho "acmetool.sh manual mode" $boldyellow
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "interactive mode to obtain & install letsencrypt ssl certs"
  echo "you will need to manually install the ssl certs to your nginx"
  echo "site ssl vhost yourself as this manual mode only obtains ssl cert"
  echo "and places them in /usr/local/nginx/conf/ssl/yourdomain.com"
  echo "directory which you reference in your nginx vhost as outlined"
  echo "at centminmod.com/nginx_configure_https_ssl_spdy.html"
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "the nginx vhost site needs to exist with valid DNS A records"
  echo "pointing to this server's IP address before continuing..."
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo
  read -ep "continue ? [y/n]: " manual_continue
  if [[ "$manual_continue" != [yY] ]]; then
    exit
  fi
  echo
  cecho "---------------------------------------------------------------------------" $boldgreen
  cecho "step 1: domain verification" $boldyellow
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "type the following manually to get a letsencrypt ssl certificate"
  echo "replacing -d domain.com -d www.domain.com with yourdomain.com name"
  echo "at end of output you will be notified if you successfully verified"
  echo "your domain name and obtained a letsencrypt ssl certificate to"
  echo "proceed to step 2 which is copying over the ssl certs to nginx"
  echo "custom directory at /usr/local/nginx/conf/ssl/yourdomain.com"
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "2 commands over 2 lines: "
  echo
  getuseragent
  echo "$0 acmeupdate"
  echo "$ACMEBINARY --force --issue -d domain.com -d www.domain.com -w /home/nginx/domains/domain.com/public -k \"$KEYLENGTH\" --useragent \"$LE_USERAGENT\" $ACMEDEBUG_OPT${ACME_PREFERRED_CHAIN}"

  echo
  cecho "---------------------------------------------------------------------------" $boldgreen
  cecho "step 2: copying ssl cert to /usr/local/nginx/conf/ssl/yourdomain.com" $boldyellow
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "replacing -d domain.com -d www.domain.com with yourdomain.com name"
  echo "& replacing all instances of domain.com with yourdomain.com name"
  echo "a log is created for troubleshooting at:"
  echo "${CENTMINLOGDIR}/acmetool.sh-debug-log-$DT.log"
  echo "if you do not currently have your domain.com.ssl.conf file, you can use"
  echo "vhost generator at centminmod.com/vhost.php enter domain name and select"
  echo "self-signed ssl yes and you should see initial openssl command instructions"
  echo "for recreating the self-signed ssl cert and the domain.com.ssl.conf vhost file"
  echo "/usr/local/nginx/conf/conf.d/domain.com.ssl.conf which also creates the required"
  echo "directory for /usr/local/nginx/conf/ssl/yourdomain.com"
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "1 command over 1 long line: "
  echo
  echo "$ACMEBINARY --installcert -d domain.com -d www.domain.com --certpath "/usr/local/nginx/conf/ssl/domain.com/domain.com-acme${ECC_SUFFIX}.cer" --keypath "/usr/local/nginx/conf/ssl/domain.com/domain.com-acme${ECC_SUFFIX}.key" --capath "/usr/local/nginx/conf/ssl/domain.com/domain.com-acme${ECC_SUFFIX}.cer" --reloadCmd /usr/bin/ngxreload --fullchainpath "/usr/local/nginx/conf/ssl/domain.com/domain.com-fullchain-acme${ECC_SUFFIX}.key${ECCFLAG}""
  cecho "---------------------------------------------------------------------------" $boldgreen

  echo
  cecho "---------------------------------------------------------------------------" $boldgreen
  cecho "step 3: manually install the ssl certs to your nginx vhost" $boldyellow
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "treat ssl cert like any other and install the ssl cert files"
  echo "as outlined at centminmod.com/nginx_configure_https_ssl_spdy.html"
  echo "with path to ssl cert files at /usr/local/nginx/conf/ssl/yourdomain.com"
  echo "note for ssl_trusted_certificate path is same as ssl_certificate for"
  echo "letsencrypt ssl so no concatenation of files is needed"
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "replacing all instances of domain.com with yourdomain.com name"
  echo "your nginx ssl vhost would have the following lines as well as"
  echo "other ssl settings outlined at centminmod.com/nginx_configure_https_ssl_spdy.html"
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo "step 2 above would of created your /usr/local/nginx/conf/conf.d/domain.com.ssl.conf"
  echo "you then replace paths for ssl_certificate, ssl_certificate_key and "
  echo "ssl_trusted_certificate with below ones"
  cecho "---------------------------------------------------------------------------" $boldgreen
  echo
  echo "ssl_certificate      /usr/local/nginx/conf/ssl/domain.com/domain.com-acme${ECC_SUFFIX}.cer;"
  echo "ssl_certificate_key  /usr/local/nginx/conf/ssl/domain.com/domain.com-acme${ECC_SUFFIX}.key;"
  echo "ssl_trusted_certificate /usr/local/nginx/conf/ssl/domain.com/domain.com-acme${ECC_SUFFIX}.cer;"
  echo
}

#####################
sslmenu_issue() {
  while :
   do

  echo
  cecho "--------------------------------------------------------" $boldyellow
  cecho "        SSL Issue Management              " $boldgreen
  cecho "--------------------------------------------------------" $boldyellow
  cecho "1).  Issue SSL Cert Staging/Test" $boldgreen
  cecho "2).  Issue SSL Cert Staging/Test HTTPS Default" $boldgreen
  cecho "3).  Issue SSL Cert Live" $boldgreen
  cecho "4).  Issue SSL Cert Live HTTPS Default" $boldgreen
  cecho "5).  Custom Webroot Issue SSL Cert Staging/Test" $boldgreen
  cecho "6).  Custom Webroot Issue SSL Cert Staging/Test HTTPS Default" $boldgreen
  cecho "7).  Custom Webroot Issue SSL Cert Live" $boldgreen
  cecho "8).  Custom Webroot Issue SSL Cert Live HTTPS Default" $boldgreen
  cecho "9).  S3 Issue SSL Cert" $boldgreen
  cecho "10). S3 Issue SSL Cert" $boldgreen
  cecho "11). S3 Issue SSL Cert" $boldgreen
  cecho "12). S3 Issue SSL Cert" $boldgreen
  cecho "13). Exit" $boldgreen
  cecho "--------------------------------------------------------" $boldyellow

  read -ep "Enter option [ 1 - 13 ] " sslmenuissue_options
  cecho "--------------------------------------------------------" $boldyellow

#########################################################

case "$sslmenuissue_options" in
1)
MENU3=1

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 issue $input_domain
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu1.log

;;
2)
MENU3=2

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 issue $input_domain d
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu2.log
;;
3)
MENU3=3

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 issue $input_domain live
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu3.log
;;
4)
MENU3=4

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 issue $input_domain lived
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu4.log
;;
5)
MENU3=5

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-issue $input_domain $input_webroot
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu5.log
;;
6)
MENU3=6

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-issue $input_domain $input_webroot d
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu6.log
;;
7)
MENU3=7

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-issue $input_domain $input_webroot live
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu7.log
;;
8)
MENU3=8

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-issue $input_domain $input_webroot lived
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu8.log
;;
9)
MENU3=9

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu9.log
;;
10)
MENU3=10

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu10.log
;;
11)
MENU3=11

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu11.log
;;
12)
MENU3=12

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu12.log
;;
13)
  MENU3=13
  break 2
;;
esac
done

}

#####################
sslmenu_renew() {
  while :
   do

  echo
  cecho "--------------------------------------------------------" $boldyellow
  cecho "        SSL Renew Management              " $boldgreen
  cecho "--------------------------------------------------------" $boldyellow
  cecho "1).   Renew SSL Cert Staging/Test" $boldgreen
  cecho "2).   Renew SSL Cert Staging/Test HTTPS Default" $boldgreen
  cecho "3).   Renew SSL Cert Live" $boldgreen
  cecho "4).   Renew SSL Cert Live HTTPS Default" $boldgreen
  cecho "5).   Custom Webroot Renew SSL Cert Staging/Test" $boldgreen
  cecho "6).   Custom Webroot Renew SSL Cert Staging/Test HTTPS Default" $boldgreen
  cecho "7).   Custom Webroot Renew SSL Cert Live" $boldgreen
  cecho "8).   Custom Webroot Renew SSL Cert Live HTTPS Default" $boldgreen
  cecho "9).   S3 Renew SSL Cert" $boldgreen
  cecho "10).  S3 Renew SSL Cert" $boldgreen
  cecho "11).  S3 Renew SSL Cert" $boldgreen
  cecho "12).  S3 Renew SSL Cert" $boldgreen
  cecho "13).  Exit" $boldgreen
  cecho "--------------------------------------------------------" $boldyellow

  read -ep "Enter option [ 1 - 13 ] " sslmenurenew_options
  cecho "--------------------------------------------------------" $boldyellow

#########################################################

case "$sslmenurenew_options" in
1)
MENU3=1

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 renew $input_domain
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu1.log

;;
2)
MENU3=2

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 renew $input_domain d
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu2.log
;;
3)
MENU3=3

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 renew $input_domain live
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu3.log
;;
4)
MENU3=4

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 renew $input_domain lived
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu4.log
;;
5)
MENU3=5

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-renew $input_domain $input_webroot
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu5.log
;;
6)
MENU3=6

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-renew $input_domain $input_webroot d
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu6.log
;;
7)
MENU3=7

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-renew $input_domain $input_webroot live
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu7.log
;;
8)
MENU3=8

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-renew $input_domain $input_webroot lived
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu8.log
;;
9)
MENU3=9

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu9.log
;;
10)
MENU3=10

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu10.log
;;
11)
MENU3=11

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu11.log
;;
12)
MENU3=12

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu12.log
;;
13)
  MENU3=13
  break 2
;;
esac
done

}

#####################
sslmenu_reissue() {
  while :
   do

  echo
  cecho "--------------------------------------------------------" $boldyellow
  cecho "        SSL Reissue Management              " $boldgreen
  cecho "--------------------------------------------------------" $boldyellow
  cecho "1).  Reissue SSL Cert Staging/Test" $boldgreen
  cecho "2).  Reissue SSL Cert Staging/Test HTTPS Default" $boldgreen
  cecho "3).  Reissue SSL Cert Live" $boldgreen
  cecho "4).  Reissue SSL Cert Live HTTPS Default" $boldgreen
  cecho "5).  Custom Webroot Reissue SSL Cert Staging/Test" $boldgreen
  cecho "6).  Custom Webroot Reissue SSL Cert Staging/Test HTTPS Default" $boldgreen
  cecho "7).  Custom Webroot Reissue SSL Cert Live" $boldgreen
  cecho "8).  Custom Webroot Reissue SSL Cert Live HTTPS Default" $boldgreen
  cecho "9).  S3 Reissue SSL Cert" $boldgreen
  cecho "10). S3 Reissue SSL Cert" $boldgreen
  cecho "11). S3 Reissue SSL Cert" $boldgreen
  cecho "12). S3 Reissue SSL Cert" $boldgreen
  cecho "13). Exit" $boldgreen
  cecho "--------------------------------------------------------" $boldyellow

  read -ep "Enter option [ 1 - 13 ] " sslmenureissue_options
  cecho "--------------------------------------------------------" $boldyellow

#########################################################

case "$sslmenureissue_options" in
1)
MENU3=1

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 reissue $input_domain
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu1.log

;;
2)
MENU3=2

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 reissue $input_domain d
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu2.log
;;
3)
MENU3=3

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 reissue $input_domain live
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu3.log
;;
4)
MENU3=4

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  $0 reissue $input_domain lived
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu4.log
;;
5)
MENU3=5

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-reissue $input_domain $input_webroot
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu5.log
;;
6)
MENU3=6

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-reissue $input_domain $input_webroot d
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu6.log
;;
7)
MENU3=7

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-reissue $input_domain $input_webroot live
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu7.log
;;
8)
MENU3=8

{
  echo
  cecho "..." $boldyellow
  enter_domainname
  enter_webroot
  $0 webroot-reissue $input_domain $input_webroot lived
  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu8.log
;;
9)
MENU3=9

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu9.log
;;
10)
MENU3=10

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu10.log
;;
11)
MENU3=11

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu11.log
;;
12)
MENU3=12

{
  echo
  cecho "..." $boldyellow
  enter_domainname

  # break 2
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu12.log
;;
13)
  MENU3=13
  break 2
;;
esac
done

}

#####################
sslmenu() {
  while :
   do

  echo
  cecho "--------------------------------------------------------" $boldyellow
  cecho "        SSL Management              " $boldgreen
  cecho "--------------------------------------------------------" $boldyellow
  cecho "1).  acemtool.sh install" $boldgreen
  cecho "2).  acmetool.sh update" $boldgreen
  cecho "3).  acmetool.sh setup" $boldgreen
  cecho "4).  Issue SSL Management" $boldgreen
  cecho "5).  Renew SSL Management" $boldgreen
  cecho "6).  Reissue SSL Management" $boldgreen
  cecho "7).  Renew All Staging /Test Certs" $boldgreen
  cecho "8).  Renew ALL Live Certs " $boldgreen
  cecho "9).  Renew All Live Certs HTTPS Default" $boldgreen
  cecho "10). Exit" $boldgreen
  cecho "--------------------------------------------------------" $boldyellow

  read -ep "Enter option [ 1 - 10 ] " sslmenu_options
  cecho "--------------------------------------------------------" $boldyellow

#########################################################

case "$sslmenu_options" in
1)
MENU3=1

{
  echo
  cecho "..." $boldyellow
  nvcheck
  install_acme
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu1.log

;;
2)
MENU3=2

{
  echo
  cecho "..." $boldyellow
  nvcheck
  update_acme
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu2.log
;;
3)
MENU3=3

{
  echo
  cecho "..." $boldyellow
  nvcheck
  setup_acme
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu3.log
;;
4)
MENU3=4

{
  echo
  cecho "..." $boldyellow
  sslmenu_issue
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu4.log
;;
5)
MENU3=5

{
  echo
  cecho "..." $boldyellow
  sslmenu_renew
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu5.log
;;
6)
MENU3=6

{
  echo
  cecho "..." $boldyellow
  sslmenu_reissue
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu6.log
;;
7)
MENU3=7

{
  echo
  cecho "..." $boldyellow
  nvcheck
  testcert=""
  getuseragent
  renew_all
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu7.log
;;
8)
MENU3=8

{
  echo
  cecho "..." $boldyellow
  nvcheck
  testcert="live"
  getuseragent
  renew_all
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu8.log
;;
9)
MENU3=9

{
  echo
  cecho "..." $boldyellow
  echo
  cecho "..." $boldyellow
  nvcheck
  testcert="lived"
  getuseragent
  renew_all
} 2>&1 | tee ${CENTMINLOGDIR}/acmetool-menu_${SCRIPT_VERSION}_${DT}_menu3-submenu9.log
;;
10)
  MENU3=10
  break
;;
esac
done

}

######################################################
case "$1" in
  manual )
{ 
  manual_mode
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-manual-mode_${DT}.log"
    ;;
  acmeinstall )
{ 
nvcheck
  install_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-install_${DT}.log"
    ;;
  acmeupdate )
{ 
nvcheck
update_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-update_${DT}.log"
    ;;
  acmesetup )
{ 
nvcheck
setup_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-setup_${DT}.log"
    ;;
  issue )
{ 
nvcheck
vhostname="$2"
testcert="$3"
getuseragent
update_acme quite
issue_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-issue_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  reissue )
{ 
nvcheck
vhostname="$2"
testcert="$3"
getuseragent
update_acme quite
reissue_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-reissue_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  reissue-only )
{ 
nvcheck
vhostname="$2"
testcert="$3"
getuseragent
update_acme quite
reissue_acme_only
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-reissue-only_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  renew )
{ 
nvcheck
vhostname="$2"
testcert="$3"
getuseragent
update_acme quite
renew_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-renew_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  webroot-issue )
{ 
nvcheck
vhostname="$2"
customwebroot="$3"
testcert="$4"
getuseragent
update_acme quite
webroot_issueacme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-webroot-issue_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  webroot-reissue )
{ 
nvcheck
vhostname="$2"
customwebroot="$3"
testcert="$4"
getuseragent
update_acme quite
webroot_reissueacme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-webroot-reissue_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  webroot-renew )
{ 
nvcheck
vhostname="$2"
customwebroot="$3"
testcert="$4"
getuseragent
update_acme quite
webroot_renewacme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-webroot-renew_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  s3issue )
  # aws s3 bucket'd
{ 
nvcheck
vhostname="$2"
testcert="$3"
getuseragent
update_acme quite
awsissue_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-awsissue_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  s3reissue )
  # aws s3 bucket'd
{ 
nvcheck
vhostname="$2"
testcert="$3"
getuseragent
update_acme quite
awsreissue_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-awsreissue_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  s3renew )
  # aws s3 bucket'd
{ 
nvcheck
vhostname="$2"
testcert="$3"
getuseragent
update_acme quite
awsrenew_acme
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-awsrenew_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
  renewall )
  # aws s3 bucket'd
{ 
nvcheck
testcert="$2"
getuseragent
renew_all
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-renewall_${DT}.log"
    ;;
  keymigrate )
{
getuseragent
keymigrate "$2" "$3" "$4"
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-keymigrate_${DT}.log"
exit "${PIPESTATUS[0]}"
    ;;
acme-menu )
  sslmenu
;;
checkdates )
  checkdate
;;
checkdomains )
  check_domains
;;
check_cfapi )
  check_cfdns_api
;;
  certonly-issue )
{ 
nvcheck
vhostname="$2"
testcert="$3"
getuseragent dns
update_acme quite
if [ "$testcert" = 'live' ]; then
  issue_acmedns 1 live
else
  issue_acmedns 1
fi
} 2>&1 | tee "${CENTMINLOGDIR}/acmesh-certonly-issue_${DT}.log"
;;
  * )
  echo
  echo " $0 {acme-menu|acmeinstall|acmeupdate|acmesetup|manual|issue|reissue|reissue-only|renew|certonly-issue|s3issue|s3reissue|s3renew|renewall|keymigrate|checkdates|checkdomains|check_cfapi}"
  echo "
 Usage Commands: 
 $0 acme-menu
 $0 acmeinstall
 $0 acmeupdate
 $0 acmesetup
 $0 manual
 $0 issue domainname
 $0 issue domainname d
 $0 issue domainname live
 $0 issue domainname lived
 $0 reissue domainname
 $0 reissue domainname d
 $0 reissue domainname live
 $0 reissue domainname lived
 $0 reissue-only domainname
 $0 reissue-only domainname live
 $0 renew domainname
 $0 renew domainname d
 $0 renew domainname live
 $0 renew domainname lived
 $0 webroot-issue domainname /path/to/custom/webroot
 $0 webroot-issue domainname /path/to/custom/webroot d
 $0 webroot-issue domainname /path/to/custom/webroot live
 $0 webroot-issue domainname /path/to/custom/webroot lived
 $0 webroot-reissue domainname /path/to/custom/webroot
 $0 webroot-reissue domainname /path/to/custom/webroot d
 $0 webroot-reissue domainname /path/to/custom/webroot live
 $0 webroot-reissue domainname /path/to/custom/webroot lived
 $0 webroot-renew domainname /path/to/custom/webroot
 $0 webroot-renew domainname /path/to/custom/webroot d
 $0 webroot-renew domainname /path/to/custom/webroot live
 $0 webroot-renew domainname /path/to/custom/webroot lived
 $0 certonly-issue domainname
 $0 certonly-issue domainname live
 $0 s3issue domainname
 $0 s3issue domainname d
 $0 s3issue domainname live
 $0 s3issue domainname lived
 $0 s3reissue domainname
 $0 s3reissue domainname d
 $0 s3reissue domainname live
 $0 s3reissue domainname lived
 $0 s3renew domainname
 $0 s3renew domainname d
 $0 s3renew domainname live
 $0 s3renew domainname lived
 $0 renewall
 $0 renewall live
 $0 renewall lived
 $0 keymigrate
 $0 keymigrate domainname
 $0 keymigrate all live
 $0 keymigrate all live due
 $0 keymigrate domainname live now
 $0 checkdates
 $0 checkdomains
 $0 check_cfapi
  "
    ;;
esac
