#!/bin/bash
#####################################################
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"
#####################################################
EMAIL=''          # Server notification email address enter only 1 address
PUSHOVER_EMAIL='' # Signup pushover.net push email notifications to mobile & tablets
ZONEINFO=Etc/UTC  # Set Timezone
NGINX_IPV='n'     # option deprecated from 1.11.5+ IPV6 support
USEEDITOR='nano'  # choice between nano or vim text editors for cmd shortcuts
FORCE_IPVFOUR='y' # curl/wget commands through script force IPv4

CUSTOMSERVERNAME='y'
CUSTOMSERVERSTRING='nginx centminmod'
PHPFPMCONFDIR='/usr/local/nginx/conf/phpfpmd'

UNATTENDED='y' # please leave at 'y' for best compatibility as at .07 release
CMVERSION_CHECK='n'
MENUEXIT_ALWAYS_YUMCHECK='y'  # also do yum check on centmin.sh exit
CMSDEBUG='n'
#####################################################
DT=$(date +"%d%m%y-%H%M%S")
# for github support
branchname='141.00beta01'
SCRIPT_MAJORVER='141'
SCRIPT_MINORVER='00'
SCRIPT_INCREMENTVER='689'
SCRIPT_VERSIONSHORT="${branchname}"
SCRIPT_VERSION="${SCRIPT_VERSIONSHORT}.b${SCRIPT_INCREMENTVER}"
SCRIPT_DATE='16/08/25'
SCRIPT_AUTHOR='eva2000 (centminmod.com)'
SCRIPT_MODIFICATION_AUTHOR='eva2000 (centminmod.com)'
SCRIPT_URL='https://centminmod.com'
COPYRIGHT="Copyright 2011-2025 CentminMod.com"
DISCLAIMER='This software is provided "as is" in the hope that it will be useful, but WITHOUT ANY WARRANTY, to the extent permitted by law; without even the implied warranty of MERCHANTABILITY OR FITNESS FOR A PARTICULAR PURPOSE. IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.'

#####################################################
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the included license.txt for futher details.
#####################################################
SCRIPT_DIR=$(readlink -f $(dirname ${BASH_SOURCE[0]}))
# CMM_PHP_SLOT is set only by "phpslot" for its child phpupgrade build (inc/php_slot.inc)
[[ "${1:-}" = phpupgrade ]] || unset CMM_PHP_SLOT CMM_PHP_SLOT_PREPARED CMM_PHP_SLOT_LOCK_FD CMM_PHP_SLOT_EXTS CMM_PHP_SLOT_EXTONLY
# a lock descriptor is this shell's own only once php_slot_lock opens it
unset PHP_SLOT_LOCK_FD
# a slot build derives these itself; inherited values must never steer a primary build
unset CMM_PHP_PREFIX CMM_PHP_CONFIG CMM_PHP_INI CMM_PHPFPM_CONF CMM_PHPFPM_UNIT CMM_PHP_SLOT_STRIP
# one PECL imap build per PHP per run (inc/imap.inc): never taken from the caller
unset PHPIMAP_PECL_BUILT

if [ "$(id -u)" != 0 ]; then
  echo "script needs to be run as root user" >&2
  if [ "$(id -Gn | grep -o wheel)" ]; then
    echo "if using a sudo user, switch to full root first:" >&2
    echo >&2
    echo "sudo -i" >&2
  fi
  exit 1
fi

if [[ "$(id -u)" = 0 ]]; then
  # account for if centmin mod installation is being
  # run within a cloud-init user data scripted session
  mkdir -p /root
  export HOME=/root
  touch $HOME/.rnd
  export RANDFILE=$HOME/.rnd
  chmod 600 $HOME/.rnd
fi

shopt -s expand_aliases
for g in "" e f; do
    alias ${g}grep="LC_ALL=C ${g}grep"  # speed-up grep, egrep, fgrep
done
#####################################################
HN=$(uname -n)
# Pre-Checks to prevent screw ups
DIR_TMP='/svr-setup'
CENTMINLOGDIR='/root/centminlogs'

source "${SCRIPT_DIR}/inc/memcheck.inc"
source "${SCRIPT_DIR}/inc/cpu_detection.inc"
TMPFSLIMIT=4000000
if [ ! -d "$DIR_TMP" ]; then
        if [[ "$TOTALMEM" -ge "$TMPFSLIMIT" ]]; then
            TMPFSENABLED=1
            RAMDISKTMPFS='y'
            echo "setting up $DIR_TMP on tmpfs ramdisk for initial install"
            mkdir -p "$DIR_TMP"
            chmod 0750 "$DIR_TMP"
            mount -t tmpfs -o size=3400M,mode=0755 tmpfs "$DIR_TMP"
            df -hT
        else
            mkdir -p "$DIR_TMP"
            chmod 0750 "$DIR_TMP"
        fi
fi

if [[ -z "$(cat /etc/resolv.conf)" ]]; then
echo ""
echo "/etc/resolv.conf is empty. No nameserver resolvers detected !! "
echo "Please configure your /etc/resolv.conf correctly or you will not"
echo "be able to use the internet or download from your server."
echo "aborting script... please re-run centmin.sh"
echo ""
exit
fi

if [ ! -f /usr/bin/wget ]; then
echo "wget not found !! "
echo "installing wget"
yum -y -q install wget
echo "aborting script... please re-run centmin.sh"
exit
fi

if [ ! -f /usr/bin/lynx ]; then
echo "installing lynx..."
yum -y -q install lynx
fi

if [ ! -f /usr/bin/unzip ]; then
yum -y -q install unzip
fi

if [ ! -f /usr/bin/bc ]; then
echo "bc not found !! "
echo "installing bc"
yum -y -q install bc
echo "bc installed"
echo "aborting script... "
echo "please re-run centmin.sh again for install"
exit
fi

if [ ! -f /usr/bin/tee ]; then
#echo "tee not found !! "
#echo "installing tee"
yum -y -q install coreutils
fi

if [ -f /var/cpanel/cpanel.config ]; then
echo "WHM/Cpanel detected.. centmin mod NOT compatible"
echo "aborting script..."
exit
fi

if [ -f /etc/psa/.psa.shadow ]; then
echo "Plesk detected.. centmin mod NOT compatible"
echo "aborting script..."
exit
fi

if [ -f /etc/init.d/directadmin ]; then
echo "DirectAdmin detected.. centmin mod NOT compatible"
echo "aborting script..."
exit
fi

if [ ! -d /var/run/php-fpm/ ]; then
    mkdir -p /var/run/php-fpm/
fi

CENTOS_ALPHATEST='y'
TESTEDCENTOSVER='10.0'
CENTOSVER=$(awk '{ print $3 }' /etc/redhat-release)
KERNEL_NUMERICVER=$(uname -r | awk -F. '{ printf("%d%03d%03d%03d\n", $1,$2,$3,$4); }')

if [ "$CENTOSVER" == 'release' ]; then
    CENTOSVER=$(awk '{ print $4 }' /etc/redhat-release | cut -d . -f1,2)
    if [[ "$(cat /etc/redhat-release | awk '{ print $4 }' | cut -d . -f1)" = '7' ]]; then
        CENTOS_SEVEN='7'
    elif [[ "$(cat /etc/redhat-release | awk '{ print $4 }' | cut -d . -f1)" = '8' ]]; then
        CENTOS_EIGHT='8'
    elif [[ "$(cat /etc/redhat-release | awk '{ print $4 }' | cut -d . -f1)" = '9' ]]; then
        CENTOS_NINE='9'
    elif [[ "$(cat /etc/redhat-release | awk '{ print $4 }' | cut -d . -f1)" = '10' ]]; then
        CENTOS_TEN='10'
    fi
fi

if [[ "$(cat /etc/redhat-release | awk '{ print $3 }' | cut -d . -f1)" = '6' ]]; then
    CENTOS_SIX='6'
fi

# Check for Redhat Enterprise Linux 7.x
if [ "$CENTOSVER" == 'Enterprise' ]; then
    CENTOSVER=$(awk '{ print $7 }' /etc/redhat-release)
    if [[ "$(awk '{ print $1,$2 }' /etc/redhat-release)" = 'Red Hat' && "$(awk '{ print $7 }' /etc/redhat-release | cut -d . -f1)" = '7' ]]; then
        CENTOS_SEVEN='7'
        REDHAT_SEVEN='y'
    fi
fi

if [[ -f /etc/system-release && "$(awk '{print $1,$2,$3}' /etc/system-release)" = 'Amazon Linux AMI' ]]; then
    CENTOS_SIX='6'
fi

# ensure only el8+ OS versions are being looked at for alma linux, rocky linux
# oracle linux, vzlinux, circle linux, navy linux, euro linux
if [ -f /etc/os-release ]; then
  EL_VERID=$(awk -F '=' '/VERSION_ID/ {print $2}' /etc/os-release | sed -e 's|"||g' | cut -d . -f1)
else
  EL_VERID="6"
fi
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

CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')

# Official GCC Toolset 15 on supported EL releases. Keep the historical flag spelling.
if [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
  DEVTOOLSETTEN='n'
  DEVTOOLSETELEVEN='n'
  DEVTOOLSETTWELVE='n'
  DEVTOOLSETTHIRTEEN='n'
  DEVTOOLSETFOURTEEN='n'
  DEVTOOLSETFIFTTEEN='y'
fi

if [[ "$FORCE_IPVFOUR" != [yY] ]]; then
  ipv_forceopt=""
  ipv_forceopt_wget=""
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
else
  ipv_forceopt='4'
  ipv_forceopt_wget=' -4'
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
fi

source "${SCRIPT_DIR}/inc/centos_seven.inc"
seven_function

cmservice() {
  servicename=$1
  action=$2
  # CentOS 6 has no systemctl: use the init script tools for every service
  if [[ "$CENTOS_SIX" = '6' ]]; then
    echo "service ${servicename} $action"
    if [[ "$CMSDEBUG" = [nN] ]]; then
      service "${servicename}" "$action"
    fi
  else
    if [[ "${servicename}" = 'php-fpm' || "${servicename}" = 'nginx' ]]; then
      echo "service ${servicename} $action"
      if [[ "$CMSDEBUG" = [nN] ]]; then
        systemctl "$action" "${servicename}.service"
      fi
    elif [[ "${servicename}" = 'mysql' || "${servicename}" = 'mysqld' ]]; then
      servicename='mariadb'
      echo "systemctl $action ${servicename}.service"
      if [[ "$CMSDEBUG" = [nN] ]]; then
        systemctl "$action" "${servicename}.service"
      fi
    else
      echo "systemctl $action ${servicename}.service"
      if [[ "$CMSDEBUG" = [nN] ]]; then
        systemctl "$action" "${servicename}.service"
      fi
    fi
  fi
}

cmchkconfig() {
  servicename=$1
  status=$2
  # CentOS 6 has no systemctl: use the init script tools for every service
  if [[ "$CENTOS_SIX" = '6' ]]; then
    echo "chkconfig ${servicename} $status"
    if [[ "$CMSDEBUG" = [nN] ]]; then
      chkconfig "${servicename}" "$status"
    fi
  else
    if [[ "${servicename}" = 'mysql' || "${servicename}" = 'php-fpm' || "${servicename}" = 'nginx' ]]; then
      echo "chkconfig ${servicename} $status"
      if [[ "$CMSDEBUG" = [nN] ]]; then
        chkconfig "${servicename}" "$status"
      fi
    else
      if [ "$status" = 'on' ]; then
        status=enable
      fi
      if [ "$status" = 'off' ]; then
        status=disable
      fi
      echo "systemctl $status ${servicename}.service"
      if [[ "$CMSDEBUG" = [nN] ]]; then
        systemctl "$status" "${servicename}.service"
      fi
    fi
  fi
}

# Optimized AMD EPYC CPU detection with boost clock awareness
# Replaces 70+ grep calls with single awk read for 20-50x performance improvement
# Covers 4 EPYC generations: Naples (7xxx), Rome (7xxx), Milan (7xxx), Genoa (9xxx)
# Function is_epyc_model() defined in inc/cpu_detection.inc for backward compatibility

# Detect total CPU count and optimal EPYC thread count
CPUS=$(grep -c "processor" /proc/cpuinfo)
EPYC_OPTIMAL=$(detect_amd_epyc_cpus)

# Apply EPYC-specific optimization if detected, otherwise use standard logic
if [[ "$CPUS" -gt '8' ]]; then
    if [[ "$EPYC_OPTIMAL" -gt '0' ]]; then
        # AMD EPYC detected - use optimal thread count for maximum boost clock
        CPUS=$EPYC_OPTIMAL
    fi
    # Note: Non-EPYC systems with >8 cores keep detected CPUS value
    # Previous code had "CPUS=$CPUS" which is a no-op
fi

# Set make threads for parallel compilation
MAKETHREADS=" -j$CPUS"

# configure .ini directory
CONFIGSCANBASE='/etc/centminmod'
CONFIGSCANDIR="${CONFIGSCANBASE}/php.d"

if [ ! -d "$CONFIGSCANBASE" ]; then
  mkdir -p "$CONFIGSCANBASE"
fi

if [ ! -d "$CONFIGSCANDIR" ]; then
  mkdir -p "$CONFIGSCANDIR"
  if [ -d /root/centminmod/php.d/ ]; then
      cp -a /root/centminmod/php.d/* "${CONFIGSCANDIR}/"
    fi
fi

# MySQL non-tmpfs based tmpdir for MySQL temp files
if [ ! -d "/home/mysqltmp" ]; then
  mkdir -p /home/mysqltmp
  chmod 1777 /home/mysqltmp
  CHOWNMYSQL=y
fi

#####################################################
# Centmin Mod Git Repo URL - primary repo
# https://github.com/centminmod/centminmod
CMGIT='https://github.com/centminmod/centminmod.git'
# Gitlab backup repo 
# https://gitlab.com/centminmod/centminmod
#CMGIT='https://gitlab.com/centminmod/centminmod.git'

# With AUTO_GITUPDATE='y' if centmin mod code install 
# directory has been setup with git environment via 
# centmin.sh menu option 23 # submenu option 1, then 
# allow centmin.sh to auto update # the centmin mod 
# code at /usr/local/src/centminmod 
# silently in background
#
# if you want to retain local centmin mod code changes
# made to files in /usr/local/src/centminmod for variables
# in centmin.sh, use persistent config file you create
# or append to at /etc/centminmod/custom_config.inc as
# outlined on official site at 
# https://centminmod.com/upgrade.html#persistent
AUTO_GITUPDATE='n'
#####################################################
LOCALCENTMINMOD_MIRROR='https://parts.centminmod.com'
LOCAL_GEOLITE_TWO_DOMAIN='https://mxmind.centminmod.com'
#####################################################
# Timestamp Install
TS_INSTALL='n'
TIME_NGINX='n'
TIME_PHPCONFIGURE='n'
TIME_MEMCACHED='n'
TIME_IMAGEMAGICK='n'
TIME_REDIS='n'

#####################################################
# Enable or disable menu mode
ENABLE_MENU='n'
DATA_MENU_ENABLE='y'  # centmin.sh menu option 21 menu

#####################################################
# CentOS 7 specific
FIREWALLD_DISABLE='y'
DNF_ENABLE='n'
DNF_COPR='y'

#####################################################
# SSH specific
# setup /etc/ssh/sshd_config.d/01-permitrootlogin.conf
# during initial install to re-enable root user SSH logins
# for EL9 systems
SSHD_REENABLE_ROOT_LOGINS='y'

#####################################################
# CSF FIREWALL
# PORTFLOOD Configuration
# https://community.centminmod.com/threads/14708/
# Setting CSFPORTFLOOD_OVERRIDE='y' allows you to 
# override default CSF Firewall PORTFLOOD values set
# by Centmin Mod initial install. If end user made
# custom changes to PORTFLOOD values, the override 
# will not work. Override only works if end user has
# not made custom changes to PORTFLOOD values to ensure
# end users customisations do not get overwritten
CSFPORTFLOOD_OVERRIDE='n'
# max hit count value allowed is 20
PORTFLOOD_COUNT=20
# lowering interval in seconds allows for more
# port flood hits against default TCP port 21
PORTFLOOD_INTERVAL=300

#####################################################
# MariaDB Jemalloc
# for MariaDB 10.4+ and higher to switch from sytem
# glibc to jemalloc memory allocator
MARIADB_JEMALLOC='n'

#####################################################
# Nginx optional alternative memory allocator
NGINX_MIMALLOC_VERSION_EL7='2.0.6'
NGINX_MIMALLOC_VERSION='2.2.4'

#####################################################
# CCACHE Configuration
CCACHEINSTALL='y'
CCACHE_YUM_INSTALL='y'
CCACHE_CPP2_DISABLE='n'
CCACHE_VER="3.7.12"
CCACHESIZE='2.5G'

#####################################################
# local geoip server version used
VPS_GEOIPCHECK_V3='n'
VPS_GEOIPCHECK_V4='y'

#####################################################
# Maxmind GeoLite2 database API Key
# https://community.centminmod.com/posts/80656/
# You can set your own Maxmind account API key via the
# MM_LICENSE_KEY variable in persistent config file
# /etc/centminmod/custom_config.inc. Centmin Mod no longer
# writes the shared API key into /etc/csf/csf.conf - the
# Centmin Mod CSF Firewall fork downloads GeoLite2 CSV data
# from the Centmin Mod mirror when MM_LICENSE_KEY is empty.
GET_CMM_MM_LICENSE_KEY=$(curl -s https://mmkey.centminmod.com/)
MM_LICENSE_KEY="$GET_CMM_MM_LICENSE_KEY"
# CSF Firewall CC_* country data source
# 'y' = CC_SRC="1" MaxMind CSV format (default, mirror-backed)
# 'n' = CC_SRC="2" db-ip.com / ipdeny country data
MM_CSF_SRC='y'

#####################################################
CHECKSEC_VERSION='3.2.0'

#####################################################
# MOTD prompt alert user if server reboot is required
# after YUM package updates, alerts Fri-Sun only
NEEDRESTART_CHECK='n'

#####################################################
# Networking
# do not edit below variables but instead set them in
# /etc/centminmod/custom_config.inc as outlined on 
# official site at 
# https://centminmod.com/upgrade.html#persistent to
# override defaults
# disable system IPv6 support
# https://wiki.centos.org/FAQ/CentOS7#head-8984faf811faccca74c7bcdd74de7467f2fcd8ee
DISABLE_IPVSIX='n'
VPS_IPSIX_CHECK_DISABLE='y' # enable will disable check server for IPv6 support and auto configure Nginx vhosts for IPv6
VPS_IPSIX_CHECK_DISABLE_DEBUG='n' # debug mode

#####################################################
# experimental use of subshells to download some
# tarballs in parallel for faster initial installs
PARALLEL_MODE=y
# compiler related
MARCH_TARGETNATIVE='y'        # for intel 64bit only set march=native, if no set to x86-64
MARCH_TARGETNATIVE_ALWAYS='n' # force native compiler to override smarter vps detection routine
CLANG='n'                     # Build Nginx with Clang compiler instead of default GCC compiler
CLANG_LTO_ENABLE='y'          # Build Nginx with Clang LTO enabled
CLANG_LTO_FULL='n'            # use full Clang LTO linker instead of LTO Thin linker for Nginx
CLANG_FOUR='n'                # Clang 4.0+ optional support https://community.centminmod.com/threads/13729/
CLANG_FIVE='n'                # Clang 5.0+ optional support https://community.centminmod.com/threads/13729/
CLANG_SIX='n'                 # Clang 6.0+ optional support https://community.centminmod.com/threads/13729/
CLANG_PHP='n'                 # PHP
CLANG_APC='n'                 # APC Cache
CLANG_MEMCACHED='n'           # Memcached menu option 10 routine
GCCINTEL_PHP='y'              # enable PHP-FPM GCC compiler with Intel cpu optimizations
PHP_PGO='n'                   # Profile Guided Optimization https://software.intel.com/en-us/blogs/2015/10/
PHP_PGO_TRAINER='legacy'      # legacy CGI or replay using a local staging manifest
PHP_PGO_REPLAY_MANIFEST=''    # absolute path to an operator-owned staging replay manifest
PHP_PGO_TRAINER_ARCHIVE=''    # optional local copy of the pinned trainer release
PHP_BOLT='n'                  # experimental post-link PHP-FPM optimization, independent of PHP_PGO
PHP_BOLT_REPLAY_MANIFEST=''   # required for BOLT alone, otherwise inherits the selected FPM workload
PHP_PGO_FALLBACK_GCC='y'      # GCC 13+ to GCC 12 fallback if PHP_PGO='y' set to workaround GCC 13+ bug09/pgo-let-it-go-php
PHP_PGO_FALLBACK_GCC11='n'    # Ultra-conservative GCC 11 fallback for PHP <=8.1 (overrides PHP_PGO_FALLBACK_GCC)
PHP_PATCH_OPENSSL_THREE='y'   # workaround compatibility patches for PHP 7.4 & 8.0 for EL9 system's OpenSSL 3.0 system library
PHP_PGO_ALWAYS='n'            # override for PHP_PGO enable for 1 cpu thread servers too
PHP_PGO_TRAINRUNS='10'        # number of runs done during PGO PHP 7 training runs
PHP_PGO_APPEND_LABEL='y'          # appen PGO label to PHP binaries built with Profile Guided Optimizations
PHP_PGO_CENTOSSIX='n'         # CentOS 6 may need GCC >4.4.7 fpr PGO so use lastest devtoolset
DEVTOOLSET_PHP='n'            # use devtoolset GCC for GCCINTEL_PHP='y'
DEVTOOLSETSIX='n'             # Enable or disable devtoolset-6 GCC 6.2 support instead of lastest devtoolset support
DEVTOOLSETSEVEN='n'           # Enable or disable devtoolset-7 GCC 7.1 support instead of devtoolset-6 GCC 6.2 support
DEVTOOLSETEIGHT='n'           # Enable or disable devtoolset-8 GCC 8 support
DEVTOOLSETNINE='n'            # Enable or disable devtoolset-9 GCC 9 support
DEVTOOLSETTEN='y'             # Enable or disable devtoolset-10 GCC 10 support
DEVTOOLSETSIXTEEN='n'         # y = GCC Toolset 16 instead of 15 on EL 8.10, 9.9, 10.3 or newer
DEVTOOLSETSIXTEEN_CXXSTD='gnu++17' # GCC 16 C++ standard; '' = no pin (GCC 16 or project default)
NGINX_DEVTOOLSETGCC='y'       # Use lastest devtoolset even for CentOS 7 nginx compiles
GENERAL_DEVTOOLSETGCC='n'     # Use lastest devtoolset whereever possible/coded
CRYPTO_DEVTOOLSETGCC='y'      # Use lastest devtoolset for libressl or openssl compiles
NGX_GSPLITDWARF='y'           # for Nginx compile https://community.centminmod.com/posts/44072/
PHP_GSPLITDWARF='y'           # for PHP compile https://community.centminmod.com/posts/44072/
PHP_LTO='n'                   # enable -flto compiler for GCC 4.8.5+ PHP-FPM compiles currently not working with PHP 7.x
NGX_LDGOLD='y'                # for Nginx compile i.e. passing ld.gold linker -fuse-ld=bfd or -fuse-ld=gold https://community.centminmod.com/posts/44037/
FLTO_COMP='y'                 # for nginx LTO compiles to control LTO compression levels on EL8 & EL9 systemsr Nginx compile i.e. passing ld.gold linker -fuse-ld=bfd or -fuse-ld=gold https://community.centminmod.com/posts/44037/
NGINX_FATLTO_OBJECTS='n'        # enable -ffat-lto-objects flag for nginx builds - much slower compile times
NGINX_NOFATLTO_OBJECTS='n'      # enable -fno-fat-lto-objects flag for nginx builds - much slower compile times
# recommended to keep NGINXOPENSSL_FATLTO_OBJECTS and NGINXOPENSSL_NOFATLTO_OBJECTS set to = n
NGINXOPENSSL_FATLTO_OBJECTS='n' # enable -ffat-lto-objects flag for nginx OpenSSL builds - much slower compile times
NGINXOPENSSL_NOFATLTO_OBJECTS='n' # enable -fno-fat-lto-objects flag for nginx OpenSSL builds - much slower compile times
NGINXCOMPILE_FORMATSEC='y'    # whether or not nginx is compiled with -Wformat -Werror=format-security flags
NGX_LDMOLD='n'                # optional mold linker https://github.com/rui314/mold
MOLD_VERSION='1.3.0'          # mold linker rpm version
MOLD_VERSION_EL8='1.11.0'     # mold linker rpm version
NGINX_SECURED='y'             # apply more secure compilation options for Nginx
NGINX_SYMBOLIC_AS_NEEDED='y'  # enable nginx options for -Wl,-Bsymbolic-functions -Wl,--as-needed
PHP_SECURED='y'               # apply more secure compilation options for PHP-FPM

# When set to =y, will disable those listed installed services 
# by default. The service is still installed but disabled 
# by default and can be re-enabled with commands:
# service servicename start; chkconfig servicename on
NSD_DISABLED='n'              # when set to =y, NSD disabled by default with chkconfig off
MEMCACHED_DISABLED='n'        # when set to =y, Memcached server disabled by default via chkconfig off
PHP_DISABLED='n'              # when set to =y, PHP-FPM disabled by default with chkconfig off
MYSQLSERVICE_DISABLED='n'     # when set to =y, MariaDB MySQL service disabled by default with chkconfig off
PUREFTPD_DISABLED='n'         # when set to =y, Pure-ftpd service disabled by default with chkconfig off
REDIS_DISABLED='n'            # when set to =y, Redis server disabled by default via chkconfig off

# Nginx Dynamic Module Switches
NGXDYNAMIC_MANUALOVERRIDE='n' # set to 'y' if you want to manually drop in nginx dynamic modules into /usr/local/nginx/modules
NGXDYNAMIC_NJS='n'
NGXDYNAMIC_XSLT='n'
NGXDYNAMIC_PERL='n'
NGXDYNAMIC_IMAGEFILTER='y'
NGXDYNAMIC_GEOIP='n'
NGXDYNAMIC_GEOIPTWOLITE='n'
NGXDYNAMIC_STREAM='n'
NGXDYNAMIC_STREAMGEOIP='n'  # nginx 1.11.3+ option http://hg.nginx.org/nginx/rev/558db057adaa
NGXDYNAMIC_STREAMREALIP='n' # nginx 1.11.4+ option http://hg.nginx.org/nginx/rev/9cac11efb205
NGXDYNAMIC_HEADERSMORE='y'
NGXDYNAMIC_SETMISC='y'
NGXDYNAMIC_ECHO='y'
NGXDYNAMIC_LUA='y'          #
NGXDYNAMIC_SRCCACHE='n'
NGXDYNAMIC_DEVELKIT='y'     #
NGXDYNAMIC_MEMC='n'
NGXDYNAMIC_REDISTWO='n'
NGXDYNAMIC_NGXPAGESPEED='n'
NGXDYNAMIC_BROTLI='y'
NGXDYNAMIC_ZSTD='n'
NGXDYNAMIC_FANCYINDEX='y'
NGXDYNAMIC_HIDELENGTH='y'
NGXDYNAMIC_TESTCOOKIE='n'
NGXDYNAMIC_VHOSTSTATS='n'
NGXDYNAMIC_AUTHJWT='y'      # used with NGINX_AUTHJWT='y'
NGXDYNAMIC_KEYVAL='y'       # used with NGINX_KEYVAL='y'
NGXDYNAMIC_RATELIMIT='y'    # used with NGINX_RATELIMIT='y'

# set = y to put nginx, php and mariadb major version updates into 503 
# maintenance mode https://community.centminmod.com/posts/26485/
NGINX_UPDATEMAINTENANCE='n'
PHP_UPDATEMAINTENANCE='n'
MARIADB_UPDATEMAINTENANCE='n'

# unattended nginx and PHP-FPM updates via tools/autoupdate.sh (menu option 4/5
# routines run from an hourly /etc/cron.d/centminmod-autoupdate entry), and
# AUTOUPDATE_OS='notify' alerts for pending OS security updates. Set in
# /etc/centminmod/custom_config.inc; see tools/autoupdate.sh for AUTOUPDATE_HOURS,
# AUTOUPDATE_DELAY_HOURS, AUTOUPDATE_EMAIL and the other AUTOUPDATE_* options
AUTOUPDATE_NGINX='n'
AUTOUPDATE_PHP='n'
AUTOUPDATE_OS='n'

# fail2ban with nftables bans for nginx via tools/fail2ban.sh, off by default.
# Set FAIL2BAN_INSTALL='y' in /etc/centminmod/custom_config.inc and run
# tools/fail2ban.sh install. FAIL2BAN_IGNOREIP lists IPs or CIDRs never banned.
FAIL2BAN_INSTALL='n'
FAIL2BAN_IGNOREIP=''

# General Configuration
NGINXCOMPILE_PIE='y'         # build nginx with Position-independent code (PIC) / Position-indendendent executables (PIEs)
PHP_SECURED_PIE='y'          # build php-fpm with Position-independent code (PIC) / Position-indendendent executables (PIEs)
NGINXUPGRADESLEEP='3'
SWITCH_NGINX_SYSTEMD='y'     # Switch to centos 7 systemd nginx service file
AUTOTUNE_CLIENTMAXBODY='y'   # auto tune client_max_body_size option in nginx.conf
AUTOHARDTUNE_NGINXBACKLOG='y' # on non-openvz systems, if enabled will override nginx default NGX_LISTEN_BACKLOG in src/os/unix/ngx_linux_config.h
USE_NGINXMAINEXTLOGFORMAT='n' # use default combined nginx log format instead of main_ext custom format for nginx amplify
NGINX_ALLOWOVERRIDE='y'      # allow centmin mod to update nginx.conf setting defaults when the defaults are revised
NGINX_SSLCACHE_ALLOWOVERRIDE='n' # dynamically tune nginx ssl_session_cache in /usr/local/nginx/conf/ssl_include.conf based on system detected memory
NGINX_PQ_GROUPS='n'          # EL9.7+: add post-quantum (ML-KEM) key exchange to nginx.conf for menu 4 / install; EL10 default 'y' only reports it; see guides/cloudflare-post-quantum-origin.md
NGINX_GZIP_MULTI_STATUS='n'  # enable HTTP Multi Status 207 gzip compression patch for Nextcloud etc https://trac.nginx.org/nginx/ticket/394
NSD_INSTALL='n'              # Install NSD (DNS Server)
NSD_VERSION='3.2.18'         # NSD Version
NTP_INSTALL='y'              # Install Network time protocol daemon
NGINXPATCH='y'               # Set to y to allow NGINXPATCH_DELAY seconds time before Nginx configure and patching Nginx
NGINX_DHPARAM_SIZE='2048'    # Default Nginx dhparam size = 2048 or 3072
NGINX_IOURING_PATCH='n'      # Experimental Nginx AIO patch for Linux 5.1+ Kernel systems only
NGINXPATCH_DELAY='1'         # Number of seconds to pause Nginx configure routine during Nginx upgrades
STRIPNGINX='y'               # set 'y' to strip nginx binary to reduce size
NGXMODULE_ALTORDER='y'       # nginx configure module ordering alternative order
NGINX_COMPILE_EXPORT='y'     # nginx compile export symbols when mixing nginx static and dynamic compiled libraries
NGINX_ZERODT='n'             # nginx zero downtime reloading on nginx upgrades
NGINX_ONETWOTHREE_COMPAT='y' # whether to allow nginx 1.23+ installs
NGINX_MAXERRBYTELIMIT='2048' # modify NGX_MAX_ERROR_STR hardcoded 2048 limit by editing value i.e. http://openresty-reference.readthedocs.io/en/latest/Lua_Nginx_API/#print
NGINX_INSTALL='y'            # Install Nginx (Webserver)
NGINX_HPACK_ALLOWED_VER='1024005'      # Max allowed Nginx version for Nginx HTTP/2 HPACK full encoding patch support
NGINX_DYNAMICTLS_ALLOWED_VER='1024005' # Max allowed Nginx version for Nginx Dynamic TLS patch support
NGINX_DEBUG='n'              # Enable & reinstall Nginx debug log nginx.org/en/docs/debugging_log.html & wiki.nginx.org/Debugging
NGINX_HTTP2='y'              # Nginx http/2 patch https://community.centminmod.com/threads/4127/
NGINX_KTLS='n'               # Enable Nginx kTLS - TLS in Kernel support if OpenSSL 3.0.x & 5.2+ Kernel detected
NGINX_HTTPPUSH='n'           # Nginx http/2 push patch https://community.centminmod.com/threads/11910/
NGINX_ZLIBNG='n'             # 64bit OS only for Nginx compiled against zlib-ng https://github.com/Dead2/zlib-ng
NGINX_TLS_FINGERPRINT='n'    # deprecated JA3 fingerprint module, source built OpenSSL 1.1.1 only https://github.com/centminmod/nginx-ssl-fingerprint
NGINX_MODSECURITY='n'        # modsecurity module support https://github.com/owasp-modsecurity/ModSecurity/wiki/Reference-Manual#Installation_for_NGINX
NGINX_MODSECURITY_JSONLOGS='n' # enable to switch to JSON log format, to switch back manually edit /usr/local/nginx/modsec/modsecurity.conf
NGINX_MODSECURITY_MAXMIND='y' # modsecurity built with libmaxminddb is failing to compile so disable it in favour of GeoIP legacy
MODSECURITY_OWASPVER='4.32.0' # owasp modsecurity ruleset https://github.com/coreruleset/coreruleset/releases
MODSECURITY_LIBVER='3.0.19'   # libmodsecurity release tag https://github.com/owasp-modsecurity/ModSecurity/releases
MODSECURITY_NGINXVER='1.0.6'  # ModSecurity-nginx connector release tag https://github.com/owasp-modsecurity/ModSecurity-nginx/releases
NGINX_REALIP='y'             # http://nginx.org/en/docs/http/ngx_http_realip_module.html
NGINX_RDNS='n'               # https://github.com/flant/nginx-http-rdns
NGINX_NJS='n'                # nginScript https://www.nginx.com/blog/
NGINX_NJS_VER='1.0.3'        # nginxScript tag version https://github.com/nginx/njslaunching-nginscript-and-looking-ahead/
NGINX_NJS_QUICKJS='n'        # with NGINX_NJS='y' build njs with the QuickJS engine so 'js_engine qjs;' works, njs stays the default engine
NGINX_NJS_QUICKJS_VER='2026-06-04' # bellard QuickJS release for NGINX_NJS_QUICKJS='y' https://bellard.org/quickjs/
NGINX_GEOIP='y'              # Nginx GEOIP module install
NGINX_GEOIPMEM='y'           # Nginx caches GEOIP databases in memory (default), setting 'n' caches to disk instead
NGINX_GEOIPTWOLITE='n'       # https://github.com/leev/ngx_http_geoip2_module
NGINX_SPDY='n'               # Nginx SPDY support
NGINX_SPDYPATCHED='n'        # Cloudflare HTTP/2 + SPDY patch https://github.com/cloudflare/sslconfig/blob/master/patches/nginx__http2_spdy.patch
NGINX_STUBSTATUS='y'         # http://nginx.org/en/docs/http/ngx_http_stub_status_module.html required for nginx statistics
NGINX_SUB='y'                # http://nginx.org/en/docs/http/ngx_http_sub_module.html
NGINX_ADDITION='y'           # http://nginx.org/en/docs/http/ngx_http_addition_module.html
NGINX_IMAGEFILTER='y'        # http://nginx.org/en/docs/http/ngx_http_image_filter_module.html
NGINX_PERL='n'               # http://nginx.org/en/docs/http/ngx_http_perl_module.html
NGINX_XSLT='n'               # http://nginx.org/en/docs/http/ngx_http_xslt_module.html
NGINX_LENGTHHIDE='n'         # https://github.com/nulab/nginx-length-hiding-filter-module
NGINX_LENGTHHIDEGIT='y'      # triggers only if NGINX_LENGTHHIDE='y'
NGINX_TESTCOOKIE='n'         # https://github.com/kyprizel/testcookie-nginx-module
NGINX_TESTCOOKIEGIT='n'      # triggers only if NGINX_TESTCOOKIE='y'
NGINX_CACHEPURGE='y'         # https://github.com/nginx-modules/ngx_cache_purge/
NGINX_ACCESSKEY='n'          #
NGINX_HTTPCONCAT='n'         # https://github.com/alibaba/nginx-http-concat
NGINX_THREADS='y'            # https://www.nginx.com/blog/thread-pools-boost-performance-9x/
NGINX_SLICE='n'              # https://nginx.org/en/docs/http/ngx_http_slice_module.html
NGINX_STREAM='y'             # http://nginx.org/en/docs/stream/ngx_stream_core_module.html
NGINX_STREAMGEOIP='y'        # nginx 1.11.3+ option http://hg.nginx.org/nginx/rev/558db057adaa
NGINX_STREAMREALIP='y'       # nginx 1.11.4+ option http://hg.nginx.org/nginx/rev/9cac11efb205
NGINX_STREAMSSLPREREAD='y'   # nginx 1.11.5+ option https://nginx.org/en/docs/stream/ngx_stream_ssl_preread_module.html
NGINX_RTMP='n'               # Nginx RTMP Module support https://github.com/arut/nginx-rtmp-module
NGINX_RTMP_HTTPFLV='n'       # nginx-http-flv-module RTMP + HTTP-FLV live streaming, replaces arut NGINX_RTMP (never both) https://github.com/winshining/nginx-http-flv-module
NGINX_RTMP_HTTPFLVVER='1.2.15' # nginx-http-flv-module release tag https://github.com/winshining/nginx-http-flv-module/releases
NGINX_FLV='n'                # http://nginx.org/en/docs/http/ngx_http_flv_module.html
NGINX_MP4='n'                # Nginx MP4 Module http://nginx.org/en/docs/http/ngx_http_mp4_module.html
NGINX_AUTHREQ='n'            # http://nginx.org/en/docs/http/ngx_http_auth_request_module.html
NGINX_JSON='y'               # json_set, nginx 1.31.5+ only (not Angie or freenginx) https://nginx.org/en/docs/http/ngx_http_json_module.html
NGINX_SECURELINK='y'         # http://nginx.org/en/docs/http/ngx_http_secure_link_module.html
NGINX_FANCYINDEX='y'         # https://github.com/aperezdc/ngx-fancyindex/releases
NGINX_FANCYINDEXVER='0.6.0'  # https://github.com/aperezdc/ngx-fancyindex/releases
NGINX_VHOSTSTATS='n'         # https://github.com/vozlt/nginx-module-vts
NGINX_AUTHJWT='n'            # auth_jwt JWT/JWKS validation module, installs jansson-devel https://github.com/kjdev/nginx-auth-jwt
NGINX_AUTHJWTVER='0.15.0'    # nginx-auth-jwt release https://github.com/kjdev/nginx-auth-jwt/releases
NGINX_KEYVAL='n'             # keyval/keyval_zone key-value store module https://github.com/kjdev/nginx-keyval
NGINX_KEYVALVER='0.5.0'      # nginx-keyval release https://github.com/kjdev/nginx-keyval/releases
NGINX_KEYVAL_REDIS='n'       # with NGINX_KEYVAL='y' add keyval_zone_redis, installs EPEL hiredis-devel, Redis calls block the nginx worker
NGINX_RATELIMIT='n'          # Redis/Valkey backed rate_limit module, needs the redis-rate-limiter Redis module https://github.com/weserv/rate-limit-nginx-module
NGINX_RATELIMITCOMMIT='f603f4c7cf9b9ca1ce82256a14d6ab15bae0f2ad' # rate-limit-nginx-module master commit, no release since v1.0.0 (2022)
NGINX_OTEL='n'               # OpenTelemetry tracing dynamic module, system OpenSSL builds only, long cmake gRPC build https://github.com/nginx/nginx-otel
NGINX_OTELVER='0.1.2'        # nginx-otel release https://github.com/nginx/nginx-otel/releases
NGINX_LIBBROTLI='n'          # https://github.com/google/ngx_brotli
NGINX_ZSTD='n'               # https://github.com/tokers/zstd-nginx-module
NGINX_LIBBROTLISTATIC='n'    # only enable if you want pre-compress brotli support and on the fly brotli disabled
NGINX_BROTLIDEP_UPDATE='n'   # experimental manual update of Google Brotli dependency in ngx_brotli
NGINX_BROTLI_NEW_METHOD='y'  # enable for ngx_brotli using brotli 1.1.0+ dependency
NGINX_PAGESPEED='n'          # Install ngx_pagespeed
NGINX_PAGESPEEDGITMASTER='n' # Install ngx_pagespeed from official github master instead  
NGXPGSPEED_VER='1.14.33.1-RC1'
NGINX_PAGESPEEDPSOL_VER='1.14.36.1'
NGINX_PASSENGER='n'          # Install Phusion Passenger requires installing addons/passenger.sh before hand
NGINX_WEBDAV='n'             # Nginx WebDAV and nginx-dav-ext-module
NGINX_EXTWEBDAVVER='3.0.0'   # nginx-dav-ext-module version
NGINX_LIBATOMIC='y'          # Nginx configured with libatomic support
NGINX_LIBATOMIC_VERSION='7.6.12' # Newer than system default 7.2 for CentOS 7 only https://github.com/ivmai/libatomic_ops/releases
NGINX_HTTPREDIS='y'          # Nginx redis http://wiki.nginx.org/HttpRedisModule
NGINX_HTTPREDISVER='0.4.1-cmm'   # Nginx redis version
NGINX_PCRE='y'               # Nginx specific pcre & pcre-jit support
NGINX_PCREJIT='y'            # Nginx configured with pcre & pcre-jit support
NGINX_PCRE_DYNAMIC='y'       # compile nginx pcre as dynamic instead of static library
NGINX_PCREVER='8.45'         # Version of PCRE used for pcre-jit support in Nginx
NGINX_PCRE_TWO='n'           # optional PCRE2 for Nginx 1.21.5+
NGINX_PCRETWOVER='10.50'     # Version of PCRE2 used for pcre-jit support in Nginx
NGINX_ZLIBCUSTOM='y'         # Use custom zlib instead of system version
NGINX_ZLIBVER='1.4'          # http://www.zlib.net/
NGINX_VIDEO='n'              # control variable when 'y' set for NGINX_SLICE='y', NGINX_RTMP='y', NGINX_FLV='y', NGINX_MP4='y'
ORESTY_HEADERSMORE='y'       # openresty headers more https://github.com/openresty/headers-more-nginx-module
ORESTY_HEADERSMOREGIT='n'    # use git master instead of version specific
NGINX_HEADERSMORE='0.42'
NGINX_CACHEPURGEVER='3.0.4'
NGINX_STICKY='n'             # deprecated third-party sticky module, use native upstream 'sticky cookie' (nginx 1.29.6+, Angie) https://github.com/Refinitiv/nginx-sticky-module-ng
NGINX_STICKYVER='master'
NGINX_UPSTREAMCHECK='n'      # nginx upstream check https://github.com/yaoweibin/nginx_upstream_check_module
NGINX_UPSTREAMCHECKVER='0.4.0'
NGINX_UPSTREAMCHECKCOMMIT='02c6c9de14ca1e60adb9f48179707c57d532d622' # master commit after v0.4.0 adding check_1.30.4+.patch for nginx 1.29.6+, empty uses the NGINX_UPSTREAMCHECKVER tag
NGINX_OPENRESTY='y'          # Agentzh's openresty Nginx modules
ORESTY_MEMCVER='0.21'        # openresty memc module https://github.com/openresty/memc-nginx-module
ORESTY_SRCCACHEVER='0.34'    # openresty subrequest cache module https://github.com/openresty/srcache-nginx-module
ORESTY_DEVELKITVER='0.3.6'  # openresty ngx_devel_kit module https://github.com/openresty/ngx_devel_kit
ORESTY_SETMISCGIT='n'        # use git master instead of version specific
ORESTY_SETMISC='y'           # openresty set-misc-nginx module https://github.com/openresty/echo-nginx-module
ORESTY_SETMISCVER='0.34'     # openresty set-misc-nginx module https://github.com/openresty/set-misc-nginx-module
ORESTY_ECHOGIT='n'           # use git master instead of version specific
ORESTY_ECHOVER='0.66'        # openresty set-misc-nginx module https://github.com/openresty/echo-nginx-module
ORESTY_REDISVER='0.15'       # openresty redis2-nginx-module https://github.com/openresty/redis2-nginx-module

LUAJIT_GITINSTALL='y'        # opt to install luajit 2.1 from dev branch http://repo.or.cz/w/luajit-2.0.git/shortlog/refs/heads/v2.1
LUAJIT_GITINSTALLVER='2.1-agentzh'   # branch version = v2.1 will override ORESTY_LUAGITVER if LUAJIT_GITINSTALL='y'

ORESTY_LUANGINX='n'             # enable or disable or ORESTY_LUA* nginx modules below
ORESTY_LUANGINXVER='0.10.32rc8'  # openresty lua-nginx-module https://github.com/openresty/lua-nginx-module
ORESTY_LUAGITVER='2.0.5'        # luagit http://luajit.org/
ORESTY_LUAMEMCACHEDVER='0.18'   # openresty https://github.com/openresty/lua-resty-memcached
ORESTY_LUAMYSQLVER='0.31'    # openresty https://github.com/openresty/lua-resty-mysql
ORESTY_LUAREDISVER='0.34'       # openresty https://github.com/openresty/lua-resty-redis
ORESTY_LUADNSVER='0.24'         # openresty https://github.com/openresty/lua-resty-dns
ORESTY_LUAUPLOADVER='0.11'      # openresty https://github.com/openresty/lua-resty-upload
ORESTY_LUAWEBSOCKETVER='0.16'   # openresty https://github.com/openresty/lua-resty-websocket
ORESTY_LUALOCKVER='0.10'        # openresty https://github.com/openresty/lua-resty-lock
ORESTY_LUASTRINGVER='0.19'      # openresty https://github.com/openresty/lua-resty-string
ORESTY_LUAREDISPARSERVER='0.13'    # openresty https://github.com/openresty/lua-redis-parser
ORESTY_LUAUPSTREAMCHECKVER='0.10'  # openresty https://github.com/openresty/lua-resty-upstream-healthcheck
ORESTY_LUALRUCACHEVER='0.15'       # openresty https://github.com/openresty/lua-resty-lrucache
ORESTY_LUARESTYCOREVER='0.1.35rc3'    # openresty https://github.com/openresty/lua-resty-core
ORESTY_LUASTREAMVER='0.0.20rc4'        # https://github.com/openresty/stream-lua-nginx-module
ORESTY_LUASTREAM='y'               # control https://github.com/openresty/stream-lua-nginx-module
NGX_LUASTREAM_FORCED='y'           # control stream-lua-nginx enabling for nginx 1.17+
ORESTY_LUAUPSTREAMVER='0.08'       # openresty https://github.com/openresty/lua-upstream-nginx-module
NGX_LUAUPSTREAM='n'                # disable https://github.com/openresty/lua-upstream-nginx-module
ORESTY_LUALOGGERSOCKETVER='0.1'    # cloudflare openresty https://github.com/cloudflare/lua-resty-logger-socket
ORESTY_LUACOOKIEVER='master'       # cloudflare openresty https://github.com/cloudflare/lua-resty-cookie
ORESTY_LUAUPSTREAMCACHEVER='0.1.1' # cloudflare openresty https://github.com/cloudflare/lua-upstream-cache-nginx-module
NGX_LUAUPSTREAMCACHE='n'           # disable https://github.com/cloudflare/lua-upstream-cache-nginx-module
LUACJSONVER='2.1.0.20'              # https://github.com/openresty/lua-cjson
ORESTY_LUALIMITTRAFFIC='n'         # optional with ORESTY_LUANGINX='y' https://github.com/openresty/lua-resty-limit-traffic
ORESTY_LUALIMITTRAFFICVER='0.09'   # lua-resty-limit-traffic release tag
ORESTY_LUAHTTP='n'                 # optional with ORESTY_LUANGINX='y' https://github.com/ledgetech/lua-resty-http
ORESTY_LUAHTTPVER='0.18.0'         # lua-resty-http release tag
ORESTY_LUAOPENSSL='n'              # optional with ORESTY_LUANGINX='y', OpenSSL 1.1.1/3.x/4.x builds only https://github.com/fffonion/lua-resty-openssl
ORESTY_LUAOPENSSLVER='1.9.0'       # lua-resty-openssl release tag
ORESTY_LUAPROMETHEUS='n'           # optional with ORESTY_LUANGINX='y' https://github.com/knyar/nginx-lua-prometheus
ORESTY_LUAPROMETHEUSVER='0.20260912' # nginx-lua-prometheus release tag
ORESTY_LUAJA4='n'                  # optional with ORESTY_LUANGINX='y', TLS JA4 needs an OpenSSL 1.1.1+ build https://github.com/nemethhh/lua-resty-ja4
ORESTY_LUAJA4VER='0.2.1'           # lua-resty-ja4 release tag

STRIPPHP='y'                 # set 'y' to strip PHP binary to reduce size
PHP_INSTALL='y'              # Install PHP /w Fast Process Manager
SWITCH_PHPFPM_SYSTEMD='y'                 # Switch to centos 7 systemd php-fpm service file https://community.centminmod.com/threads/16511/
FPM_PHPFPM_INSTALLDIR='/home/installdir'  # default directory for PHP-FPM INSTALL_ROOT routines
ZSTD_LOGROTATE_PHPFPM='n'    # initial install only for zstd compressed log rotation community.centminmod.com/threads/16371/
PHP_PATCH='y'                # Apply PHP patches if they exist
PHP_MYSQLND_PATCH_FIX='y'    # Apply PHP 7.3 backported mysqlnd patch for MariaDB for PHP <=7.2 https://community.centminmod.com/posts/86953/
PHP_TUNING='n'               # initial php-fpm install auto tuning
PHPFPM_CHILDREN_AUTO='y'     # php-fpm.conf template installs (initial install, menu 5 overwrite): pm.max_children = 2x CPU threads (min 8, max template value); skipped if PHP_TUNING='y'
PHP_HUGEPAGES='n'            # explicit huge pages for PHP OPcache: EL7/EL8, and EL9/EL10 (reserves vm.nr_hugepages for the OPcache segment)
PHP_OPCACHE_JIT='n'          # opt-in OPcache tracing JIT for PHP 8.0+ (zz-opcache-tuning.ini), applied on PHP installs and menu 5 upgrades
PHP_OPCACHE_JIT_BUFFER='64M' # opcache.jit_buffer_size used when PHP_OPCACHE_JIT='y'
PHP_CUSTOMSSL='n'            # compile php-fpm against openssl 1.0.2+ or libressl 2.3+ whichever nginx uses
PHP_CUSTOMSSL_FORCE='n'      # unless force enabled PHP_CUSTOMSSL is disabled on EL7 systems due to additional work needed
PHPMAKETEST=n                # set to y to enable make test after PHP make for diagnostic purposes
AUTODETECPHP_OVERRIDE='n'    # when enabled, php updates will always reinstall all php extensions even if minor php version
PHP_PCREJIT_STACKSIZE_ADJUST='n' # when enabled, allows you to raise PHP's default PCRE JIT stack size https://github.com/php/php-src/pull/2910
PHP_PCREJIT_STACKSIZE='512'  # value to raise PHP PCRE JIT stack size when PHP_PCREJIT_STACKSIZE_ADJUST='y' set on centmin.sh menu option 5 runs

PHPGEOIP_ALWAYS='y'          # GeoIP php extension is always reinstalled on php recompiles
PHPIMAGICK_ALWAYS='y'        # imagick php extension is always reinstalled on php recompiles
PHP_SRC_FAILFAST='y'            # 'n' disables ONLY the pre-yuminstall mirror preflight abort;
                                # tarball/extraction validation always aborts (disabling that
                                # would restore the reported bug)
PHP_TARBALL_MINBYTES='3000000'  # size floor; real php-8.x tarballs are 12-20MB
PHPGEOIP_MAXVERNUM='80200'      # skip legacy geoip PHP ext at/above this php-config --vernum
PHPMEMCACHE_MAXVERNUM='80700'   # skip memcache PHP ext (not memcached) at/above this php-config --vernum
PHPMCRYPT_MAXVERNUM='80600'     # skip mcrypt PECL ext at/above this PHP version ID
PHPSWOOLE_MAXVERNUM='80600'     # skip swoole PHP ext at/above this php-config --vernum
PHP_EXTRA_MIRRORS=''            # space separated extra PHP mirror base URLs - the ONLY way to
                                # add a custom mirror (phpgeolocation clobbers PHP_MIRRORURL)
# PHP_MIRROR_LIST_OVERRIDE is a test-only hook (undocumented in custom_config):
# when set it REPLACES the entire mirror list (used by test T2)
PHPDEBUGMODE='n'             # --enable-debug PHP compile flag
PHP_CLEAN_COREDUMPS='y'      # remove PHP-FPM core dumps when PHPDEBUGMODE='n' set
PHPIMAP='y'                  # Disable or Enable PHP Imap extension (PHP 8.4+ builds it from PECL)
PHPFINFO='n'                 # Disable or Enable PHP File Info extension
PHPFINFO_STANDALONE='n'      # Disable or Enable PHP File Info extension as standalone module
PHPPCNTL='y'                 # Disable or Enable PHP Process Control extension
PHPINTL='y'                  # Disable or Enable PHP intl extension
PHPRECODE=n                  # Disable or Enable PHP Recode extension
PHPSNMP='y'                  # Disable or Enable PHP SNMP extension
PHPIMAGICK='y'               # Disable or Enable PHP ImagicK extension
PHPMAILPARSE='y'             # Disable or Enable PHP mailparse extension
PHPIONCUBE='n'               # Disable or Enable Ioncube Loader via addons/ioncube.sh
PHPMSSQL='n'                 # Disable or Enable MSSQL server PHP extension
PHPTIMEZONEDB='y'            # timezonedb PHP extension updated https://pecl.php.net/package/timezonedb
PHPTIMEZONEDB_VER='2026.6'   # timezonedb PHP extension version
PHPMSSQL_ALWAYS='n'          # mssql php extension always install on php recompiles
PHPEMBED='y'                 # built php with php embed SAPI library support --enable-embed=shared

PHPSWOOLE='n'                # https://pecl.php.net/package/swoole
PHPSWOOLE_VER='5.1.6'
PHPSWOOLE_EIGHT_ZERO_VER='5.1.8'
PHPSWOOLE_EIGHT_ONE_VER='6.1.15'
PHPSWOOLE_EIGHT_TWO_VER='6.3.3'
PHPSWOOLE_EIGHT_THREE_VER='6.3.3'
PHPSWOOLE_EIGHT_FOUR_VER='6.3.3'
PHPSWOOLE_EIGHT_FIVE_VER='6.3.3'
PHPSWOOLE_FIVE_VER='2.0.5' # max PHP 5.0 supported version
PHPSWOOLE_SEVEN_ZERO_VER='4.3.5' # max PHP 7.0 supported version
PHPSWOOLE_SEVEN_ONE_VER='4.5.11' # max PHP 7.1 supported version
PHP_LIBGD_EXTERNAL='y'       # optional use external libgd instead of bundled PHP gd version
PHP_GD_AVIF='y'              # enable external libgd with AVIF support for PHP >8.1
PHP_LIBS_VERSIONLOCK='y'     # versionlock non-base repo packages PHP links against, menu 5 updates them

LIBGD_EXTERNAL_VER='2.3.3'   # https://github.com/libgd/libgd/releases

PHP_FTPEXT='y'              # ftp PHP extension
PHP_MEMCACHE='y'            # memcache PHP extension 
PHP_MEMCACHED='y'           # memcached PHP extension
FFMPEGVER='0.6.0'
SUHOSINVER='0.9.38'

PHPREDIS='y'                # redis PHP extension install
PHPREDIS_IGBINARY='n'       # opt in to igbinary support in modern PhpRedis builds
PHPREDIS_STABLE='n'         # prefer release tarballs over automatic Git selection
REDISPHP_VER='4.3.0'            # redis PHP version for PHP <7.x
REDISPHPSEVEN_VER='5.3.7'       # redis PHP version for PHP 7.0.x to 7.1.x
REDISPHPSEVENTWO_VER='6.0.2'    # redis PHP version for PHP 7.2.x to 7.3.x
REDISPHPSEVENFOUR_VER='6.4.0'   # redis PHP version for PHP >=7.4.x (including 8.6)
REDISPHP_GIT='n'                # pull php 7 redis extension from git or pecl downloads
PHPMONGODB='n'              # MongoDB PHP extension install
MONGODBPHP_VER='1.7.5'      # MongoDB PHP version
MONGODBPHP_SEVEN_ZERO_VER='1.9.2' # MongoDB max PHP =<7.0 version
MONGODBPHP_SEVEN_VER='1.11.1'     # MongoDB max PHP 7.1+ version
MONGODBPHP_EIGHT_VER='1.13.0'
MONGODBPHP_EIGHTTWO_VER='1.21.16'     # MongoDB PHP version
MONGODBPHP_EIGHTTHREE_VER='1.21.16'   # MongoDB PHP 8.3+ version
MONGODBPHP_EIGHTFOUR_VER='1.21.16'    # MongoDB PHP 8.4+ version
MONGODBPHP_EIGHTFIVE_VER='1.21.16'    # MongoDB PHP 8.5 version
MONGODBPHP_EIGHTSIX_VER='2.6.0'       # MongoDB PHP 8.6+ version (2.x: 1.21.x does not build on PHP 8.6)
MONGODB_SASL='n'            # SASL not working yet leave = n
PDOPGSQL_PHPVER=''          # empty = build pdo-pgsql with libpq5-devel in /usr, 17 = with /usr/pgsql-17
PHP_LIBZIP='n'              # use newer libzip instead of PHP embedded zip
PHP_ARGON='y'               # alias for PHP_LIBZIP, when PHP_ARGON='y' then PHP_LIBZIP='y'
LIBZIP_VER='1.11.4'          # required for PHP 7.2 + with libsodium & argon2
LIBSODIUM_VER='1.0.22'      # https://github.com/jedisct1/libsodium/releases
LIBSODIUM_NATIVE='n'        # optimise for specific cpu not portable between different cpu modules
LIBARGON_VER='20190702'     # https://github.com/P-H-C/phc-winner-argon2
PHP_MCRYPTPECL='y'          # PHP 7.2 deprecated mcrypt support so this adds it back as PECL extension
PHP_MCRYPTPECLVER='1.0.9'   # https://pecl.php.net/package/mcrypt
PHPZOPFLI='n'               # enable zopfli php extension https://github.com/kjdev/php-ext-zopfli
PHPZOPFLI_ALWAYS='n'        # zopfli php extension always install on php recompiles
PHP_BROTLI='n'              # brotli php extension https://github.com/kjdev/php-ext-brotli
PHPFPM_BROTLI_SOURCE='y'    # php-fpm loads source built brotli 1.2.1 until distro brotli has the CVE-2026-111497 fix, tools/phpfpm-brotli.sh
PHPFPM_BROTLI_RPM='y'       # with PHPFPM_BROTLI_SOURCE='y', install a Centmin Mod patched distro brotli rpm instead when one matches the installed release
PHP_LZFOUR='n'              # lz4 php extension https://github.com/kjdev/php-ext-lz4
PHP_LZF='n'                 # lzf php extension https://github.com/php/pecl-file_formats-lzf php-ext-lzf
PHP_ZSTD='n'                # zstd php extension https://github.com/kjdev/php-ext-zstd
PHP_PIE_INSTALL='n'         # y = build supported PHP extensions with PHP PIE https://github.com/php/pie instead of PECL tarballs, falls back to PECL
PHP_PIE_VER='1.5.5'         # pinned PIE release https://github.com/php/pie/releases
PHP_PIE_SHA256='2ca0dff6868f1b53c095625674deef38ac698588e0a25e4321cd834a5b7553bc' # sha256 of that release's pie.phar

SHORTCUTS='y'                # shortcuts

POSTGRESQL='n'               # set to =y to install PostgreSQL server, devel packages and pdo-pgsql PHP extension
POSTGRESQL_SERVER='y'        # set to =n with POSTGRESQL='y' for pdo-pgsql PHP extension only, no local server
POSTGRESQL_BRANCHVER='18'   # PostgreSQL version for a new server: 16, 17, 18, or 19 on EL9/EL10 https://www.postgresql.org/

IMAGEMAGICK_HEIF='n'           # experimental ImageMagick HEIF image format support
IMAGEMAGICK_SEVEN='n'          # for EL8/EL9 ImageMagick7 7.x install instead of ImageMagick 6.x
IMAGEMAGICK_SOURCE_INSTALL='n' # ImageMagick 7 source install with HEIC support
PHP_IMAGEMAGICK_SEVEN_USE_REMI_LIBZIP='y' # If IMAGEMAGICK_SEVEN is enabled use REMI libzip
LIBDE265_VER='1.1.3'
LIBHEIF_VER='1.23.7'

# Redis server
REDIS_SERVER_INSTALL='y'      # Install redis server by default on initial install
########################################################
# Choice of installing MariaDB 5.2 via RPM or via MariaDB 5.2 CentOS YUM Repo
# If MDB_YUMREPOINSTALL=y and MDB_INSTALL=n then MDB_VERONLY version 
# number won't have any effect in determining version of MariaDB 5.2.x to install. 
# YUM Repo will install whatever is latest MariaDB 5.2.x version available via the YUM REPO

# MariaDB MySQL default client and server character set utf8 or utf8mb4 options
# only applies during initial Centmin Mod install and can be overrident via
# persistent config file /etc/centminmod/custom_config.inc prior to initial Centmin Mod install
SET_DEFAULT_MYSQLCHARSET='utf8'
# Experimental initial my.cnf sizing only; never creates/enforces cgroup limits.
# Opt in via custom_config.inc; requires AlmaLinux 9/10 and cgroup v2 (141 only).
MYSQL_CGROUP_DETECTION='n'
MDB_INSTALL='n'             # Install via RPM MariaDB MySQL Server replacement (Not recommended for VPS with less than 256MB RAM!)
MDB_YUMREPOINSTALL='y'      # Install MariaDB 5.5 via CentOS YUM Repo
MARIADB_INSTALLTENTWO='n'     # MariaDB 10.2 YUM default install if set to yes
MARIADB_INSTALLTENTHREE='n'   # MariaDB 10.3 YUM default install if set to yes
MARIADB_INSTALLTENFOUR='n'    # MariaDB 10.4 YUM default install if set to yes
MARIADB_INSTALLTENFIVE='n'    # MariaDB 10.5 YUM default install if set to yes
MARIADB_INSTALLTENSIX='y'     # MariaDB 10.6 YUM default install if set to yes
MARIADB_INSTALLTENELEVEN='n'  # MariaDB 10.11 YUM default install if set to yes
MARIADB_INSTALLELEVENFOUR='n' # MariaDB 11.4 YUM default install if set to yes
MARIADB_INSTALLELEVENEIGHT='n' # MariaDB 11.8 YUM default install if set to yes
MARIADB_INSTALLTWELVETHREE='n' # MariaDB 12.3 YUM default install if set to yes

MYSQLADMIN_SHELL='y'          # enable centmin.sh menu option 6
POSTGRESQL_MENU='n'           # enable centmin.sh menu option 8

# Define current MariaDB version
MDB_VERONLY='5.2.14'
MDB_BUILD='122'
MDB_VERSION="${MDB_VERONLY}-${MDB_BUILD}"     # Use this version of MariaDB ${MDB_VERONLY}

# Define previous MariaDB version for proper upgrade
MDB_PREVERONLY='5.2.12'
MDB_PREBUILD='115'
MDB_PREVERSION="${MDB_PREVERONLY}-${MDB_PREBUILD}"     # Use this version of MariaDB ${MDB_VERONLY}
########################################################


# Optionally, if you want to install MariaDB instead of standard MySQL you can do. 
# Set MDB_INSTALL=y and MYSQL_INSTALL='n'
MYSQL_INSTALL='n'            # Install official Oracle MySQL Server (MariaDB alternative recommended)
SENDMAIL_INSTALL='n'         # Install Sendmail (and mailx) set to y and POSTFIX_INSTALL=n for sendmail
POSTFIX_INSTALL=y            # Install Postfix (and mailx) set to n and SENDMAIL_INSTALL=y for sendmail
# Nginx
NGINX_VERSION='1.31.11'            # Use this version of Nginx
NGINX_ANGIE_VERSION='Angie-1.12.5' # Angie 1.12.0+ turns on 'resolver conf' (/etc/resolv.conf) by default, 'resolver off;' restores the old behaviour
NGINX_ANGIE_ACME='y'           # Angie builds only: --with-http_acme_module (Angie 1.5.0+), idle until a vhost uses acme_client https://en.angie.software/angie/docs/configuration/modules/http/http_acme/
FREENGINX_VERSION='1.30.4'     # Maxim's Freenginx fork https://freenginx.org/en/download.html
FREENGINX_INSTALL='n'          # Use Freenginx fork instead of official Nginx
FREENGINX_BACKPORT_PATCHES='n' # Backport Freenginx fixes to official Nginx
NGINX_VHOSTSSL='y'             # enable centmin.sh menu 2 prompt to create self signed SSL vhost 2nd vhost conf
NGINXBACKUP='y'
NGINX_STAPLE_CACHE_OVERRIDE='n' # Enable will override Nginx OCSP stapling cache refresh time of 3600 seconds
NGINX_STAPLE_CACHE_TTL='86400'  # Nginx OCSP stapling cache refresh time in seconds override default 3600
NGINXCPU_AUTOTUNE_NEW='y'    # revised nginx worker_proccess auto tuned settings for >12 cpu thread based servers
ZSTD_LOGROTATE_NGINX='n'     # initial install only for zstd compressed log rotation community.centminmod.com/threads/16371/
VHOST_PRESTATICINC='y'       # add pre-staticfiles-local.conf & pre-staticfiles-global.conf include files
NGINXDIR='/usr/local/nginx'
NGINXCONFDIR="${NGINXDIR}/conf"
NGINXBACKUPDIR='/usr/local/nginxbackup'
NGINX_MAINHOSTNAME_BLANK_INDEX='n'  # if enabled main hostname public web root /usr/local/nginx/html/index.html will be blank

# control variables post vhost creation
# whether cloudflare.conf include file is uncommented (enabled) or commented out (disabled)
VHOSTCTRL_CLOUDFLAREINC='n'
# whether autoprotect-$vhostname.conf include file is uncommented (enabled) or commented out (disabled)
VHOSTCTRL_AUTOPROTECTINC='y'
##################################
## Nginx SSL options
# OpenSSL
NGINX_PRIORITIZECHACHA='n' # https://community.centminmod.com/posts/67042/
SSL_PROTOCOL_MODERN='y'         # switch Nginx HTTPS to disabel TLSv1.0 & TLSv1.1 by default and support TLSv1.2 minimum
DISABLE_TLSONEZERO_PROTOCOL='n' # disable TLS 1.0 protocol by default industry is moving to deprecate for security
NOSOURCEOPENSSL='y'        # set to 'y' to disable OpenSSL source compile for system default YUM package setup
OPENSSL_VERSION='1.1.1w'                   # Use this version of OpenSSL http://openssl.org/
OPENSSL_VERSIONFALLBACK='1.1.1w'           # fallback if OPENSSL_VERSION uses openssl 1.1.x branch
OPENSSL_VERSION_OLDOVERRIDE='1.1.1w'       # override version if persist config OPENSSL_VERSION variable is out of date
OPENSSL_QUIC_VERSION='OpenSSL_1_1_1w+quic' # quicTLS OpenSSL fork version
OPENSSL_THREADS='y'        # control whether openssl 1.1 branch uses threading or not
OPENSSL_TLSONETHREE='y'    # whether OpenSSL 1.1.1 builds enable TLSv1.3
OPENSSL_CUSTOMPATH='/opt/openssl'  # custom directory path for OpenSSL 1.0.2+
OPENSSL_ALMA_PATCHES='y'   # OpenSSL 1.1.1w builds: apply the security fixes AlmaLinux 9 backports to compat-openssl11
OPENSSL_ALMA_PATCHES_STRICT='n' # stop the OpenSSL 1.1.1w build when those fixes cannot be applied
CLOUDFLARE_PATCHSSL='n'    # set 'y' to implement Cloudflare's chacha20 patch https://github.com/cloudflare/sslconfig
CLOUDFLARE_ZLIB='y'        # use Cloudflare optimised zlib fork https://blog.cloudflare.com/cloudflare-fights-cancer/
CLOUDFLARE_ZLIB_DYNAMIC='y' # compile nginx CF zlib as a dynamically instead of statically
CLOUDFLARE_ZLIB_OPENSSL='n' # compile dynamically custom OpenSSL against Cloudflare zlib library
CLOUDFLARE_ZLIBRESET='y'   # if CLOUDFLARE_ZLIB='n' set, then revert gzip compression level from 9 to 5 automatically
CLOUDFLARE_ZLIBRAUTOMAX='n' # don't auto raise nginx gzip compression level to 9 if using Cloudflare zlib
CLOUDFLARE_ZLIBPHP='n'     # use Cloudflare optimised zlib fork for PHP-FPM zlib instead of system zlib
CLOUDFLARE_ZLIBDEBUG='n'   # make install debug verbose mode
CLOUDFLARE_ZLIBVER='1.4.0'
NGINX_DYNAMICTLS='n'          # set 'y' and recompile nginx https://blog.cloudflare.com/optimizing-tls-over-tcp-to-reduce-latency/
OPENSSLECDSA_PATCH='n'        # https://community.centminmod.com/posts/57725/
OPENSSLECDHX_PATCH='n'        # https://community.centminmod.com/posts/57726/
OPENSSLEQUALCIPHER_PATCH='n'  # https://community.centminmod.com/posts/57916/
PRIORITIZE_CHACHA_OPENSSL='n' # https://community.centminmod.com/threads/15708/

# LibreSSL
LIBRESSL_SWITCH='n'        # if set to 'y' it overrides OpenSSL as the default static compiled option for Nginx server
LIBRESSL_VERSION='4.4.1'   # Use this version of LibreSSL http://www.libressl.org/

# BoringSSL
# build path exists but is not verified; not needed for post-quantum key exchange
BORINGSSL_SWITCH='n'       # if set to 'y' it overrides OpenSSL as the default static compiled option for Nginx server
BORINGSSL_SHARED='y'       # build boringssl as shared library so nginx can dynamically compile boringssl
BORINGSSL_DIR="/opt"

# AWS-LC
AWS_LC_SWITCH='n'             # if set to 'y' overrides OpenSSL as default for Nginx https://github.com/aws/aws-lc
AWS_LC_VERSION='v5.19.0'       # version as per https://github.com/aws/aws-lc/tags
AWS_LC_DIR="/opt"
AWS_LC_SWITCH_BUILD_TESTS='n' # run AWS-LC build tests
AWS_LC_FORCECOMPILE='n'       # 'y' compiles AWS-LC even when the installed build already matches AWS_LC_VERSION
AWS_LC_RPM='y'                # 'y' installs AWS-LC from the Centmin Mod aws-lc-custom RPM (EL8/9/10 x86_64, AWS_LC_DIR=/opt); falls back to a source build
AWS_LC_RPM_MIRROR=''          # base URL of the aws-lc-custom RPMs; empty = ${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/aws-lc
##################################

# Choose whether to compile Nginx --with-google_perftools_module
# no longer used in Centmin Mod v1.2.3-eva2000.01 and higher
GPERFTOOLS_SOURCEINSTALL='n'
GPERFTOOLS_TMALLOCLARGEPAGES='y'  # set larger page size for tcmalloc --with-tcmalloc-pagesize=32
LIBUNWIND_VERSION='1.2.1'           # note google perftool specifically requies v0.99 and no other
GPERFTOOLS_VERSION='2.6.3'        # Use this version of google-perftools

# Choose whether to compile PCRE from source. Note PHP 5.3.8 already includes PCRE
PCRE_SOURCEINSTALL='n'     
PCRE_VERSION='8.45'          # PCRE version

# PHP and Cache/Acceleration
IMAGICKPHP_VER='3.4.4'         # PHP extension for imagick
IMAGICKPHP_SEVEN_VER='3.8.1'   # PHP extension for imagick
MAILPARSEPHP_VER='2.1.6'       # https://pecl.php.net/package/mailparse
MAILPARSEPHP_COMPATVER='3.1.3' # For PHP 7.0-7.3
MAILPARSEPHPSEVENFOUR_COMPATVER='3.2.3' # For PHP 7.4+
PHPIMAP_PECL_VER='1.0.3'         # https://pecl.php.net/package/imap for PHP 8.4-8.5 (imap left PHP core in 8.4)
PHPIMAP_PECL_EIGHTSIX_COMMIT='c441c79add125f5a01f88332805221edeebe47b0' # PHP 8.6+: php/pecl-mail-imap commit with the PHP 8.6 build fix (1.0.3 fails)
MEMCACHED_INSTALL='y'          # Install Memcached
LIBEVENT_VERSION='2.1.13'      # Use this version of Libevent
MEMCACHED_VERSION='1.6.47'    # Use this version of Memcached server
MEMCACHED_TLS='n'             # TLS support https://github.com/memcached/memcached/wiki/ReleaseNotes1513
MEMCACHE_VERSION='3.0.8'      # Use this version of Memcache
MEMCACHE_COMPATVER='4.0.5.1'  # For PHP 7
MEMCACHEDPHP_VER='2.2.0'      # Memcached PHP extension not server
MEMCACHEDPHP_SEVENVER='3.1.5' # Memcached PHP 7 only extension version
LIBMEMCACHED_YUM='y'          # switch to YUM install instead of source compile
LIBMEMCACHED_VER='1.0.18'     # libmemcached version for source compile
TWEMPERF_VER='0.1.1'

PHP_OVERWRITECONF='y'       # whether to show the php upgrade prompt to overwrite php-fpm.conf
PHP_VERSION='8.3.36'        # Use this version of PHP
PHP_MIRRORURL='https://www.php.net'
PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
# Default PHP for a direct centmin.sh install: bump PHP_VERSION_DEFAULT, never
# the PHP_VERSION line above. Installers write their chosen version into that
# line of this tracked file, so changing it in git makes cmupdate's stash pop
# conflict. The stock 8.3.36 value means no installer changed it.
PHP_VERSION_DEFAULT='8.3.38'
if [[ "$PHP_VERSION" = '8.3.36' ]]; then
  PHP_VERSION="$PHP_VERSION_DEFAULT"
fi
XCACHE_VERSION='3.2.0'      # Use this version of Xcache
APCCACHE_VERSION='3.1.13'   # Use this version of APC Cache
IGBINARY_VERSION='1.2.1'
IGBINARY_INSTALL='y'        # install or not igbinary support for APC and Memcached server
IGBINARYGIT='y'
ZOPCACHEDFT='y'
ZOPCACHECACHE_VERSION='7.0.5'   # for PHP <=5.4 https://pecl.php.net/package/ZendOpcache
ZOPCACHE_OVERRIDE='n'           # =y will override PHP 5.5, 5.6, 7.0 inbuilt Zend OpCache version
# Python
PYTHON_VERSION='2.7.10'       # Use this version of Python for CentOS 7 only
PYTHON_INSTALL_ALTERNATIVES='n' # For EL8+ to install Python 3.6 and set unversioned binary alternatives
ALT_PYTHON_VER_LABEL='3.6'    # For EL8+ OSes only i.e. python3.6 binary
ALT_PYTHON_VER='36'           # For EL8+ OSes only i.e. python36 package
SIEGE_VERSION='4.1.5'
SIEGEINSTALL='n'

CURL_TIMEOUTS=' --max-time 5 --connect-timeout 5'
AXEL_VER='2.6'               # Axel source compile version https://github.com/axel-download-accelerator/axel/releases
USEAXEL='n'                  # whether to use axel download accelerator or wget
###############################################################
# experimental Intel compiled optimisations 
# when auto detect Intel based processors
INTELOPT='n'
# GCC optimization level choices: -O2 or -O3 or -Ofast (only for GCC via CLANG=n)
GCC_OPTLEVEL='-O3'
# https://gcc.gnu.org/onlinedocs/gcc/Optimize-Options.html
# enabled will set -falign-functions=32 for GCC compiles of Nginx and PHP-FPM and pigz
GCC_FALIGN_FUNCTION='n'
# LTO CPUS
CPUS_LTO=$(grep -c "processor" /proc/cpuinfo)

# experimental custom RPM compiled packages to replace source 
# compiled versions for 64bit systems only
FPMRPM_LIBEVENT='n'
FPMRPM_MEMCACHED='n'
CENTALTREPO_DISABLE='y'
RPMFORGEREPO_DISABLE='n'
AXIVOREPO_DISABLE='y'
REMIREPO_DISABLE='n'
ATRPMSREPO_DISABLE='y'
VARNISHREPO_DISABLE='y'

# ensure any attempts of building custom curl version that is 
# located at /usr/local/ or /usr prefix won't 
# conflict and impact php-fpm builds
ENSURE_SYSTEM_PHP_CURL_USED='n'

# custom curl/libcurl RPM for 7.44 and higher
# enable with CUSTOM_CURLRPM='y'
# use at own risk as it can break the system
# info at http://mirror.city-fan.org/ftp/contrib/sysutils/Mirroring/
CUSTOM_CURLRPM='n'
CUSTOM_CURLRPMVER='7.47.1-2.0'       # custom curl/libcurl version
CUSTOM_CURLLIBSSHVER='1.6.0-4.0'     # libssh2 version
CUSTOM_CURLRPMCARESVER='1.10.0-6.0'  # c-ares version
CUSTOM_CURLRPMSYSURL='http://mirror.city-fan.org/ftp/contrib/sysutils/Mirroring'
CUSTOM_CURLRPMLIBURL='http://mirror.city-fan.org/ftp/contrib/libraries'

# wget source compile version
WGET_VERSION='1.20.3'
WGET_VERSION_SEVEN='1.20.3'
WGET_VERSION_EIGHT='1.25.0'
WGET_VERSION_NINE='1.25.0'
WGET_VERSION_TEN='1.25.0'

# TCP BBR congestion control
TCP_BBR_ENABLE='n'
# TCP Fast Open
TCP_FASTOPEN_ENABLE='n'
# EL8/EL9/EL10: net.ipv4.tcp_tw_reuse = 2 (loopback-only TIME_WAIT reuse) instead of 0
TCP_TW_REUSE_LOOPBACK='y'

# centmin.sh curl options
if [ -f /etc/os-release ]; then
  OS_PRETTY_NAME=$(cat /etc/os-release | awk -F '=' '/PRETTY_NAME/ {print $2}' | sed -e 's| (| |g' -e 's|)| |g' -e 's| Core ||g' -e 's|"||g')
else
  OS_PRETTY_NAME="CentOS 6.10 Final"
fi
CURL_AGENT_VERSION=$(curl -V 2>&1 | head -n 1 |  awk '{print $1"/"$2}')
CURL_AGENT="${CURL_AGENT_VERSION} ${OS_PRETTY_NAME}"
CURL_CPUMODEL=$(awk -F: '/model name/{print $2}' /proc/cpuinfo | sort | uniq -c | xargs | sed -e 's|(R)||g' -e 's|(TM)||g' -e 's|Intel Core|Intel|g' -e 's|CPU ||g' -e 's|-Core|C|g' -e 's|@ |@|g');
CURL_CPUSPEED=$(awk -F: '/cpu MHz/{print $2}' /proc/cpuinfo | sort | uniq| sed -e s'|      ||g' | xargs | awk '{sum = 0; for (i = 1; i <= NF; i++) sum += $i; sum /= NF; printf("%.0f\n",sum)}')
###############################################################
# cloudflare authenticated origin pull cert
# setup https://community.centminmod.com/threads/13847/
CLOUDFLARE_AUTHORIGINPULLCERT='https://gist.githubusercontent.com/centminmod/020e3580eb03f1c36ced83b94fe4e1c5/raw/origin.crt'
VHOST_CFAUTHORIGINPULL='y'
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
# centmin.sh menu option 22 specific options
WPPLUGINS_ALL='n'           # do not install additional plugins
WPCLI_CE_QUERYSTRING_INCLUDED='n' # no longer used: tracking-only query strings are always cached
WPCLI_SUPERCACHEPLUGIN='n'  # https://community.centminmod.com/threads/5102/
# Cache Enabler version for menu 22 and nvwp sites that don't pick one (CMWP_CACHE / nvwp -c):
# 'n' = latest Cache Enabler from WordPress.org, 'y' = Cache Enabler 1.4.9 (2020, unmaintained)
CACHE_ENABLER_LEGACY_CACHE='n'
###############################################################
# php configured --with-mysql-sock=${PHP_MYSQLSOCKPATH}/mysql.sock
PHP_MYSQLSOCKPATH='/var/lib/mysql'
###############################################################
# Letsencrypt integration via addons/acmetool.sh auto detection
# in centmin.sh menu option 2, 22, and /usr/bin/nv nginx vhost
# generators. You can control whether or not to enable or disable
# integration detection in these menu options
LETSENCRYPT_DETECT='n'
###############################################################
# centmin.sh menu trigger settings
SKIP_INITIAL_PIP_UPDATES='y'
SKIP_PIP_UPDATES='y'
SKIP_FIXPHPFPM_HTTPPROXY='n'
SKIP_FIXWP_UPDATER='n'
SKIP_CSF_MAXMIND_REGO='n'
SKIP_CHECKIPVSIX='n'
SKIP_LIBC_FIX='n'
###############################################################

MACHINE_TYPE=$(uname -m) # Used to detect if OS is 64bit or not.

if [ "${ARCH_OVERRIDE}" ]; then
  ARCH=${ARCH_OVERRIDE}
else
  if [ "${MACHINE_TYPE}" == 'x86_64' ]; then
      ARCH='x86_64'
      MDB_ARCH='amd64'
  else
      ARCH='i386'
  fi
fi

if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
  AXEL_VER='2.16.1'
elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  AXEL_VER='2.16.1'
elif [[ "$CENTOS_NINE" -eq '9' ]]; then
  AXEL_VER='2.16.1'
elif [[ "$CENTOS_TEN" -eq '10' ]]; then
  AXEL_VER='2.16.1'
fi

if [[ "$CENTOS_TEN" -eq '10' ]]; then
  PHP_PID_PATH='/run/php-fpm/php-fpm.pid'
  PHP_PID_PATHDIR='/run/php-fpm/'
elif [[ "$CENTOS_NINE" -eq '9' ]]; then
  PHP_PID_PATH='/run/php-fpm/php-fpm.pid'
  PHP_PID_PATHDIR='/run/php-fpm/'
elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  PHP_PID_PATH='/run/php-fpm/php-fpm.pid'
  PHP_PID_PATHDIR='/run/php-fpm/'
else
  PHP_PID_PATH='/var/run/php-fpm/php-fpm.pid'
  PHP_PID_PATHDIR='/var/run/php-fpm/'
fi

if [[ "$CENTOS_SIX" -eq '6' ]]; then
  # disable axel due to issues with php.net new cdn download system
  # https://community.centminmod.com/posts/72398/
  USEAXEL='n'
fi

# ensure clang alternative to gcc compiler is used only for 64bit OS
# if [[ "$(uname -m)" != 'x86_64' ]]; then
#     CLANG='n'
# fi

# Function to detect if we're in a container
is_container() {
    # Check for Docker
    [ -f /.dockerenv ] && return 0
    
    # Check for other container indicators
    [ -f /run/.containerenv ] && return 0  # Podman
    
    # Check if systemd is PID 1
    [ "$(readlink /proc/1/exe)" != "/usr/lib/systemd/systemd" ] && return 0
    
    # Check cgroup for container indicators
    grep -q 'docker\|lxc\|kubepods' /proc/1/cgroup 2>/dev/null && return 0
    
    return 1
}

# Function to start MariaDB based on environment
start_mariadb() {
    local quiet=false
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            -q|--quiet)
                quiet=true
                shift
                ;;
            *)
                shift
                ;;
        esac
    done
    
    if is_container; then
        [[ "$quiet" != "true" ]] && echo "Container environment detected, starting MariaDB directly..."
        
        # Check if MariaDB is already running
        if pgrep -x "mariadbd" > /dev/null; then
            [[ "$quiet" != "true" ]] && echo "MariaDB is already running (PID: $(pgrep -x mariadbd))"
            return 0
        fi
        
        # Ensure mysql user owns the data directory
        chown -R mysql:mysql /var/lib/mysql 2>/dev/null || true
        
        # Start MariaDB using mysqld_safe
        [[ "$quiet" != "true" ]] && echo "Starting MariaDB with mysqld_safe..."
        if [[ "$quiet" == "true" ]]; then
            sudo -u mysql /usr/bin/mysqld_safe --datadir=/var/lib/mysql --user=mysql >/dev/null 2>&1 &
        else
            sudo -u mysql /usr/bin/mysqld_safe --datadir=/var/lib/mysql --user=mysql &
        fi
        
        # Wait for startup with timeout
        local timeout=30
        local count=0
        
        while [ $count -lt $timeout ]; do
            if pgrep -x "mariadbd" > /dev/null; then
                [[ "$quiet" != "true" ]] && echo "MariaDB started successfully (PID: $(pgrep -x mariadbd))"
                return 0
            fi
            sleep 1
            ((count++))
        done
        
        [[ "$quiet" != "true" ]] && echo "Failed to start MariaDB within ${timeout} seconds"
        return 1
    else
        [[ "$quiet" != "true" ]] && echo "Systemd environment detected, using systemctl..."
        if [[ "$quiet" == "true" ]]; then
            systemctl start mariadb -q
        else
            systemctl start mariadb
        fi
        return $?
    fi
}

# Function to stop MariaDB based on environment
stop_mariadb() {
    local quiet=false
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            -q|--quiet)
                quiet=true
                shift
                ;;
            *)
                shift
                ;;
        esac
    done
    
    if is_container; then
        [[ "$quiet" != "true" ]] && echo "Container environment detected, stopping MariaDB directly..."
        
        # Try graceful shutdown first
        if command -v "${ALIAS_MYSQLADMIN}" >/dev/null 2>&1; then
            if [[ "$quiet" == "true" ]]; then
                ${ALIAS_MYSQLADMIN} shutdown >/dev/null 2>&1 || true
            else
                ${ALIAS_MYSQLADMIN} shutdown 2>/dev/null || true
            fi
        fi
        
        # Force kill if still running
        pkill mysqld_safe 2>/dev/null || true
        pkill mariadbd 2>/dev/null || true
        
        # Wait for processes to stop
        local timeout=10
        local count=0
        while [ $count -lt $timeout ] && pgrep -x "mariadbd" > /dev/null; do
            sleep 1
            ((count++))
        done
        
        if pgrep -x "mariadbd" > /dev/null; then
            [[ "$quiet" != "true" ]] && echo "Warning: MariaDB may still be running"
            return 1
        else
            [[ "$quiet" != "true" ]] && echo "MariaDB stopped successfully"
            return 0
        fi
    else
        if [[ "$quiet" == "true" ]]; then
            systemctl stop mariadb -q
        else
            systemctl stop mariadb
        fi
        return $?
    fi
}

# Function to restart MariaDB based on environment
restart_mariadb() {
    local quiet=false
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            -q|--quiet)
                quiet=true
                shift
                ;;
            *)
                shift
                ;;
        esac
    done
    
    if is_container; then
        [[ "$quiet" != "true" ]] && echo "Container environment detected, restarting MariaDB directly..."
        if [[ "$quiet" == "true" ]]; then
            stop_mariadb -q
            sleep 2
            start_mariadb -q
        else
            stop_mariadb
            sleep 2
            start_mariadb
        fi
        return $?
    else
        if [[ "$quiet" == "true" ]]; then
            systemctl restart mariadb -q
        else
            systemctl restart mariadb
        fi
        return $?
    fi
}

# Function to enable MariaDB service (only for systemd)
enable_mariadb() {
    local quiet=false
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            -q|--quiet)
                quiet=true
                shift
                ;;
            *)
                shift
                ;;
        esac
    done
    
    if ! is_container; then
        if [[ "$quiet" == "true" ]]; then
            systemctl enable mariadb -q
        else
            systemctl enable mariadb
        fi
        return $?
    else
        [[ "$quiet" != "true" ]] && echo "Container environment: MariaDB service enable not applicable"
        return 0
    fi
}

# Function to get MariaDB status
status_mariadb() {
    local quiet=false
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            -q|--quiet)
                quiet=true
                shift
                ;;
            *)
                shift
                ;;
        esac
    done
    
    if is_container; then
        if pgrep -x "mariadbd" > /dev/null; then
            if [[ "$quiet" == "true" ]]; then
                # In quiet mode, just return success/failure
                ${ALIAS_MYSQL} -u root -e "SELECT 1;" &>/dev/null
                return $?
            else
                echo "MariaDB is running (PID: $(pgrep -x mariadbd))"
                # Try to connect to verify it's responding
                if ${ALIAS_MYSQL} -u root -e "SELECT 1;" &>/dev/null; then
                    echo "MariaDB is accepting connections"
                else
                    echo "MariaDB is running but not accepting connections"
                fi
                return 0
            fi
        else
            [[ "$quiet" != "true" ]] && echo "MariaDB is not running"
            return 1
        fi
    else
        if [[ "$quiet" == "true" ]]; then
            systemctl status mariadb -q --no-pager
        else
            systemctl status mariadb --no-pager
        fi
        return $?
    fi
}

# Function to check if MariaDB is active
is_mariadb_active() {
    local quiet=false
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            -q|--quiet)
                quiet=true
                shift
                ;;
            *)
                shift
                ;;
        esac
    done
    
    if is_container; then
        if [[ "$quiet" == "true" ]]; then
            pgrep -x "mariadbd" > /dev/null 2>&1 && return 0 || return 1
        else
            pgrep -x "mariadbd" > /dev/null && return 0 || return 1
        fi
    else
        if [[ "$quiet" == "true" ]]; then
            systemctl is-active mariadb -q >/dev/null 2>&1 && return 0 || return 1
        else
            [[ "$(systemctl is-active mariadb)" = 'active' ]] && return 0 || return 1
        fi
    fi
}

if [[ "$CENTOS_SIX" = '6' ]]; then
  # CentOS 6 has no systemd, and MariaDB 10.4 runs as mysqld, not the mariadbd
  # the container checks above look for: use the mysql init script instead
  el6_mysql_service() {
    local action=$1
    shift
    if [[ "$1" = '-q' || "$1" = '--quiet' ]]; then
      service mysql "$action" >/dev/null 2>&1
    else
      service mysql "$action"
    fi
  }
  start_mariadb() { el6_mysql_service start "$@"; }
  stop_mariadb() { el6_mysql_service stop "$@"; }
  restart_mariadb() { el6_mysql_service restart "$@"; }
  status_mariadb() { el6_mysql_service status "$@"; }
  is_mariadb_active() { service mysql status >/dev/null 2>&1; }
  enable_mariadb() { chkconfig mysql on; }
fi

if [[ "$1" = 'install' ]]; then
  INITIALINSTALL='y'
  export INITIALINSTALL='y'
fi

# source "${SCRIPT_DIR}/inc/mainmenu.inc"
# source "${SCRIPT_DIR}/inc/mainmenu_cli.inc"
# source "${SCRIPT_DIR}/inc/ramdisk.inc"
source "${SCRIPT_DIR}/inc/core_functions.inc"
source "${SCRIPT_DIR}/inc/configfile_submenu.inc"
source "${SCRIPT_DIR}/inc/fastmirrors.conf"
source "${SCRIPT_DIR}/inc/sync.inc"
source "${SCRIPT_DIR}/inc/qrencode.inc"
source "${SCRIPT_DIR}/inc/tcp.inc"
source "${SCRIPT_DIR}/inc/customrpms.inc"
source "${SCRIPT_DIR}/inc/pureftpd.inc"
source "${SCRIPT_DIR}/inc/htpasswdsh.inc"
source "${SCRIPT_DIR}/inc/gcc.inc"
source "${SCRIPT_DIR}/inc/entropy.inc"
source "${SCRIPT_DIR}/inc/cpucount.inc"
source "${SCRIPT_DIR}/inc/motd.inc"
# Perl-DBD-MySQL conflict management for MariaDB
if [[ -f "${SCRIPT_DIR}/inc/perl_mysql_utils.inc" ]]; then
    source "${SCRIPT_DIR}/inc/perl_mysql_utils.inc"
fi
source "${SCRIPT_DIR}/inc/cpcheck.inc"
source "${SCRIPT_DIR}/inc/lowmem.inc"
source "${SCRIPT_DIR}/inc/memcheck.inc"
source "${SCRIPT_DIR}/inc/ccache.inc"
source "${SCRIPT_DIR}/inc/bookmark.inc"
source "${SCRIPT_DIR}/inc/centminlogs.inc"
source "${SCRIPT_DIR}/inc/yumskip.inc"
source "${SCRIPT_DIR}/inc/questions.inc"
source "${SCRIPT_DIR}/inc/downloads_centosfive.inc"
source "${SCRIPT_DIR}/inc/downloads_centossix.inc"
source "${SCRIPT_DIR}/inc/downloads_centosseven.inc"
source "${SCRIPT_DIR}/inc/downloads_centoseight.inc"
source "${SCRIPT_DIR}/inc/downloads_centosnine.inc"
source "${SCRIPT_DIR}/inc/downloads_centosten.inc"
source "${SCRIPT_DIR}/inc/downloadlinks.inc"
source "${SCRIPT_DIR}/inc/libzip.inc"
source "${SCRIPT_DIR}/inc/libxml.inc"
source "${SCRIPT_DIR}/inc/downloads.inc"
source "${SCRIPT_DIR}/inc/yumpriorities.inc"
source "${SCRIPT_DIR}/inc/yuminstall.inc"
source "${SCRIPT_DIR}/inc/centoscheck.inc"
source "${SCRIPT_DIR}/inc/axelsetup.inc"
source "${SCRIPT_DIR}/inc/phpfpmdir.inc"
source "${SCRIPT_DIR}/inc/nginx_backup.inc"
source "${SCRIPT_DIR}/inc/nsd_submenu.inc"
source "${SCRIPT_DIR}/inc/nsd_install.inc"
source "${SCRIPT_DIR}/inc/nsdsetup.inc"
source "${SCRIPT_DIR}/inc/nsd_reinstall.inc"
source "${SCRIPT_DIR}/inc/compress.inc"
source "${SCRIPT_DIR}/inc/compress_php.inc"
source "${SCRIPT_DIR}/inc/nginx_logformat.inc"
source "${SCRIPT_DIR}/inc/logrotate_nginx.inc"
source "${SCRIPT_DIR}/inc/logrotate_phpfpm.inc"
source "${SCRIPT_DIR}/inc/logrotate_mysql.inc"
source "${SCRIPT_DIR}/inc/nginx_mimetype.inc"
source "${SCRIPT_DIR}/inc/openssl_install.inc"
source "${SCRIPT_DIR}/inc/brotli.inc"
source "${SCRIPT_DIR}/inc/zstd_nginx.inc"
source "${SCRIPT_DIR}/inc/nginx_patch.inc"
source "${SCRIPT_DIR}/inc/fastopen.inc"
source "${SCRIPT_DIR}/inc/mod_security.inc"
source "${SCRIPT_DIR}/inc/nginx_configure.inc"
# source "${SCRIPT_DIR}/inc/nginx_configure_openresty.inc"
source "${SCRIPT_DIR}/inc/geoip.inc"
source "${SCRIPT_DIR}/inc/luajit.inc"
source "${SCRIPT_DIR}/inc/phpinfo.inc"
source "${SCRIPT_DIR}/inc/nginx_install.inc"
source "${SCRIPT_DIR}/inc/nginx_upgrade.inc"
source "${SCRIPT_DIR}/inc/mailparse.inc"
source "${SCRIPT_DIR}/inc/imagick_install.inc"
source "${SCRIPT_DIR}/inc/memcached_install.inc"
source "${SCRIPT_DIR}/inc/redis_submenu.inc"
source "${SCRIPT_DIR}/inc/redis.inc"
source "${SCRIPT_DIR}/inc/mongodb.inc"
source "${SCRIPT_DIR}/inc/swoole.inc"
source "${SCRIPT_DIR}/inc/zopfli.inc"
source "${SCRIPT_DIR}/inc/php_mssql.inc"
source "${SCRIPT_DIR}/inc/mysql_proclimit.inc"
source "${SCRIPT_DIR}/inc/mysqltmp.inc"
source "${SCRIPT_DIR}/inc/setmycnf.inc"
source "${SCRIPT_DIR}/inc/mariadb_switch103.inc"
source "${SCRIPT_DIR}/inc/mariadb_switch1011.inc"
source "${SCRIPT_DIR}/inc/mariadb_install102.inc"
source "${SCRIPT_DIR}/inc/mariadb_install103.inc"
source "${SCRIPT_DIR}/inc/mariadb_install104.inc"
source "${SCRIPT_DIR}/inc/mariadb_install105.inc"
source "${SCRIPT_DIR}/inc/mariadb_install106.inc"
source "${SCRIPT_DIR}/inc/mariadb_install1011.inc"
source "${SCRIPT_DIR}/inc/mariadb_install114.inc"
source "${SCRIPT_DIR}/inc/mariadb_install118.inc"
source "${SCRIPT_DIR}/inc/mariadb_install123.inc"
source "${SCRIPT_DIR}/inc/mariadb_install.inc"
source "${SCRIPT_DIR}/inc/mysql_install.inc"
source "${SCRIPT_DIR}/inc/mysqladmin.inc"
source "${SCRIPT_DIR}/inc/mariadb_submenu.inc"
source "${SCRIPT_DIR}/inc/postgresql.inc"
source "${SCRIPT_DIR}/inc/postgresql_submenu.inc"
source "${SCRIPT_DIR}/inc/psqladmin.inc"
source "${SCRIPT_DIR}/inc/zendopcache_tweaks.inc"
source "${SCRIPT_DIR}/inc/php_extraopts.inc"
source "${SCRIPT_DIR}/inc/mysql_legacy.inc"
source "${SCRIPT_DIR}/inc/imap.inc"
source "${SCRIPT_DIR}/inc/fileinfo.inc"
source "${SCRIPT_DIR}/inc/php_configure.inc"
source "${SCRIPT_DIR}/inc/phpng_download.inc"
source "${SCRIPT_DIR}/inc/php_upgrade.inc"
source "${SCRIPT_DIR}/inc/php_slot.inc"
source "${SCRIPT_DIR}/inc/php_pie.inc"
source "${SCRIPT_DIR}/inc/php_patch.inc"
source "${SCRIPT_DIR}/inc/suhosin_setup.inc"
source "${SCRIPT_DIR}/inc/nginx_pagespeed.inc"
source "${SCRIPT_DIR}/inc/nginx_modules.inc"
source "${SCRIPT_DIR}/inc/nginx_modules_openresty.inc"
source "${SCRIPT_DIR}/inc/sshd.inc"
source "${SCRIPT_DIR}/inc/openvz_stack.inc"
source "${SCRIPT_DIR}/inc/siegeinstall.inc"
source "${SCRIPT_DIR}/inc/python_install.inc"
source "${SCRIPT_DIR}/inc/nginx_addvhost.inc"
source "${SCRIPT_DIR}/inc/wpsetup.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade53.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade55.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade10.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade101.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade102.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade103.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade104.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade105.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade106.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade1011.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade114.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade118.inc"
source "${SCRIPT_DIR}/inc/mariadb_upgrade123.inc"
source "${SCRIPT_DIR}/inc/nginx_errorpage.inc"
source "${SCRIPT_DIR}/inc/sendmail.inc"
source "${SCRIPT_DIR}/inc/postfix.inc"
source "${SCRIPT_DIR}/inc/diskalert.inc"
source "${SCRIPT_DIR}/inc/phpsededit.inc"
source "${SCRIPT_DIR}/inc/csfinstall.inc"
source "${SCRIPT_DIR}/inc/csftweaks.inc"
source "${SCRIPT_DIR}/inc/xcache_installask.inc"
source "${SCRIPT_DIR}/inc/xcache_install.inc"
source "${SCRIPT_DIR}/inc/xcache_reinstall.inc"
source "${SCRIPT_DIR}/inc/igbinary.inc"
source "${SCRIPT_DIR}/inc/apcprotect.inc"
source "${SCRIPT_DIR}/inc/apcinstall.inc"
source "${SCRIPT_DIR}/inc/apcreinstall.inc"
source "${SCRIPT_DIR}/inc/timezonedb.inc"
source "${SCRIPT_DIR}/inc/zendopcache_55ini.inc"
source "${SCRIPT_DIR}/inc/zendopcache_install.inc"
source "${SCRIPT_DIR}/inc/zendopcache_upgrade.inc"
source "${SCRIPT_DIR}/inc/zendopcache_reinstall.inc"
source "${SCRIPT_DIR}/inc/zendopcache_submenu.inc"
source "${SCRIPT_DIR}/inc/ffmpeginstall.inc"
source "${SCRIPT_DIR}/inc/shortcuts_install.inc"
source "${SCRIPT_DIR}/inc/memcacheadmin.inc"
source "${SCRIPT_DIR}/inc/mysqlsecure.inc"
source "${SCRIPT_DIR}/inc/pcre.inc"
source "${SCRIPT_DIR}/inc/jemalloc.inc"
source "${SCRIPT_DIR}/inc/zlib.inc"
source "${SCRIPT_DIR}/inc/letsdebug.inc"
source "${SCRIPT_DIR}/inc/google_perftools.inc"
source "${SCRIPT_DIR}/inc/updater_submenu.inc"
source "${SCRIPT_DIR}/inc/centminfinish.inc"
source "${SCRIPT_DIR}/inc/datamanager.inc"

checkcentosver
mysqltmpdir

# echo $1
if [[ "$1" = 'install' ]]; then
  INITIALINSTALL='y'
  export INITIALINSTALL='y'
  cpcheck initialinstall || exit $?
else
  cpcheck || exit $?
fi

if [ ! -f /etc/centminmod-release ];then
echo "$SCRIPT_VERSION" > /etc/centminmod-release
else
  if [[ "$SCRIPT_VERSION" != "$(cat /etc/centminmod-release)" ]]; then
  echo "$SCRIPT_VERSION" > /etc/centminmod-release
  fi
fi

if [ -f /etc/centminmod-versionlog ];then
  if [[ "$SCRIPT_VERSION" != "$(cat /etc/centminmod-versionlog)" ]]; then
  echo "$SCRIPT_VERSION #`date`" >> /etc/centminmod-versionlog
  fi
else
  echo "$SCRIPT_VERSION #`date`" >> /etc/centminmod-versionlog
fi

if [ ! -f /usr/bin/cminfo_updater ]; then
    setupdate
    /usr/bin/cminfo_updater
else
    setupdate
    /usr/bin/cminfo_updater
fi

if [ ! -x /usr/bin/cminfo ]; then
    chmod 0700 /usr/bin/cminfo
fi

if [[ "$GPERFTOOLS_TMALLOCLARGEPAGES" = [yY] ]]; then
    TCMALLOC_PAGESIZE='32'
else
    TCMALLOC_PAGESIZE='8'
fi

if [[ ! -f /proc/user_beancounters ]]; then
    if [[ -f /usr/bin/systemd-detect-virt && "$(/usr/bin/systemd-detect-virt)" = 'lxc' ]]; then
        CHECK_LXD='y'
        if [ -d /etc/profile.d ]; then
            echo "export LANG=en_US.UTF-8" >> /etc/profile.d/locale.sh
            echo "export LANGUAGE=en_US.UTF-8" >> /etc/profile.d/locale.sh
            source /etc/profile.d/locale.sh
        fi
    elif [[ -f $(which virt-what) ]]; then
        VIRT_WHAT_OUTPUT=$(virt-what | xargs)
        if [[ $VIRT_WHAT_OUTPUT == *'openvz'* ]]; then
            CHECK_LXD='n'
        elif [[ $VIRT_WHAT_OUTPUT == *'lxc'* ]]; then
            CHECK_LXD='y'
            if [ -d /etc/profile.d ]; then
                echo "export LANG=en_US.UTF-8" >> /etc/profile.d/locale.sh
                echo "export LANGUAGE=en_US.UTF-8" >> /etc/profile.d/locale.sh
                source /etc/profile.d/locale.sh
            fi
        fi
    fi
fi

# auto enable nginx brotli module if Intel Skylake or newer cpus exist
# newer cpus allow brotli compressed nginx files to be served faster
# https://community.centminmod.com/posts/70527/
# if [[ "$(grep -o 'avx512' /proc/cpuinfo | uniq)" = 'avx512' ]]; then
#   NGXDYNAMIC_BROTLI='y'
#   NGXDYNAMIC_ZSTD='n'
#   NGINX_LIBBROTLI='y'
#   NGINX_BROTLIDEP_UPDATE='y'
# fi

###############################################################
# The default is stable, you can change this to development if you wish
#ARCH_OVERRIDE='i386'
# Uncomment the above line if you are running a 32bit Paravirtulized Xen VPS
# on a 64bit host node.

# YOU SHOULD NOT NEED TO MODIFY ANYTHING BELOW THIS LINE  +++++++++++++++++++
# JUST RUN chmod +x ./centmin.sh && ./centmin.sh
#
###############################################################
KEYPRESS_PARAM='-s -n1 -p'   # Read a keypress without hitting ENTER.
    # -s means do not echo input.
    # -n means accept only N characters of input.
    # -p means echo the following prompt before reading input
ASKCMD="read $KEYPRESS_PARAM "
# MACHINE_TYPE=`uname -m` # Used to detect if OS is 64bit or not.

CUR_DIR=$SCRIPT_DIR # Get current directory.
CM_INSTALLDIR=$CUR_DIR

if [[ "$CENTOS_SIX" -eq '6' ]]; then
  # CentOS 6 defaults to EOL MariaDB 10.4, the newest MariaDB release with CentOS 6
  # packages (archive.mariadb.org); 10.5+ has no centos6 repo and its 404 breaks yum
  MARIADB_INSTALLTENTWO='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENFOUR='y'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENSIX='n'
  MARIADB_INSTALLTENELEVEN='n'
  MARIADB_INSTALLELEVENFOUR='n'
fi

if [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  # el8 OSes will default to MariaDB 10.11 LTS releases
  MARIADB_INSTALLTENTWO='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENFOUR='n'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENSIX='n'
  MARIADB_INSTALLTENELEVEN='y'
  MARIADB_INSTALLELEVENFOUR='n'
  # use system OpenSSL 1.1.1 by default
  OPENSSL_SYSTEM_USE='y'
fi

if [[ "$CENTOS_NINE" -eq '9' ]]; then
  # el9 OSes will default to MariaDB 10.11 LTS releases
  MARIADB_INSTALLTENTWO='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENFOUR='n'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENSIX='n'
  MARIADB_INSTALLTENELEVEN='y'
  MARIADB_INSTALLELEVENFOUR='n'
  # use system OpenSSL by default (3.0.7 on EL9.0-9.6, 3.5 on EL9.7+)
  OPENSSL_SYSTEM_USE='y'
fi

if [[ "$CENTOS_TEN" -eq '10' ]]; then
  # el10 OSes will default to MariaDB 10.11 LTS releases
  MARIADB_INSTALLTENTWO='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENFOUR='n'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENSIX='n'
  MARIADB_INSTALLTENELEVEN='y'
  MARIADB_INSTALLELEVENFOUR='n'
  # use system OpenSSL by default (3.2 on EL10.0, 3.5 on EL10.1+)
  OPENSSL_SYSTEM_USE='y'
  # the EL10 crypto policy gives nginx post-quantum key exchange: 'y' only reports
  # its state after menu 4 / install, never edits nginx.conf ('n' turns that off)
  NGINX_PQ_GROUPS='y'
  IMAGEMAGICK_SEVEN='y'
  NGINX_PCRE_TWO='y'
  # do not need to compile libgd 2.3 system gd 2.3 exists
  PHP_LIBGD_EXTERNAL='n'
fi

if [ -f "${CM_INSTALLDIR}/inc/custom_config.inc" ]; then
  if [ -f /usr/bin/dos2unix ]; then
    dos2unix -q "inc/custom_config.inc"
  fi
    source "${SCRIPT_DIR}/inc/custom_config.inc"
    if [ -d "${CENTMINLOGDIR}" ]; then
        cat "inc/custom_config.inc" > "${CENTMINLOGDIR}/inc-custom-config-settings_${DT}.log"
    fi
fi

if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
    # default is at /etc/centminmod/custom_config.inc
  if [ -f /usr/bin/dos2unix ]; then
    dos2unix -q "${CONFIGSCANBASE}/custom_config.inc"
  fi
    source "${CONFIGSCANBASE}/custom_config.inc"
    if [ -d "${CENTMINLOGDIR}" ]; then
        cat "${CONFIGSCANBASE}/custom_config.inc" > "${CENTMINLOGDIR}/etc-centminmod-custom-config-settings_${DT}.log"
    fi
fi

if [[ "$CENTOS_TEN" -eq '10' ]]; then
  # EL10 has no ImageMagick 6 packages, so a custom_config.inc IMAGEMAGICK_SEVEN='n' cannot apply
  IMAGEMAGICK_SEVEN='y'
fi

phpredis_igbinary_validate || exit $?

# run after custom_config.inc is sourced so persistent DISABLE_IPVSIX,
# FORCE_IPVFOUR and SKIP_CHECKIPVSIX overrides are honoured (skipped on
# initial install, as it was inside cpcheck)
if [[ "$INITIALINSTALL" != [yY] ]] && [[ -z "$SKIP_CHECKIPVSIX" || "$SKIP_CHECKIPVSIX" = 'n' ]]; then
  checkipvsix
fi

#########################################################
# MariaDB Install Version Override Mutual Exclusion
# When user sets a specific MariaDB version in custom_config.inc,
# disable conflicting OS-default version flags for clean selection
# Supports EL8/EL9/EL10 (default 10.11) overrides. EL8/EL9 can still
# opt into EOL MariaDB 10.6 with MARIADB_INSTALLTENSIX='y'
#########################################################
if [[ "$MARIADB_INSTALLTWELVETHREE" = [yY] ]]; then
  MARIADB_INSTALLELEVENEIGHT='n'
  MARIADB_INSTALLELEVENFOUR='n'
  MARIADB_INSTALLTENELEVEN='n'
  MARIADB_INSTALLTENSIX='n'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENFOUR='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENTWO='n'
elif [[ "$MARIADB_INSTALLELEVENEIGHT" = [yY] ]]; then
  MARIADB_INSTALLTWELVETHREE='n'
  MARIADB_INSTALLELEVENFOUR='n'
  MARIADB_INSTALLTENELEVEN='n'
  MARIADB_INSTALLTENSIX='n'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENFOUR='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENTWO='n'
elif [[ "$MARIADB_INSTALLELEVENFOUR" = [yY] ]]; then
  MARIADB_INSTALLTWELVETHREE='n'
  MARIADB_INSTALLELEVENEIGHT='n'
  MARIADB_INSTALLTENELEVEN='n'
  MARIADB_INSTALLTENSIX='n'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENFOUR='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENTWO='n'
elif [[ "$MARIADB_INSTALLTENSIX" = [yY] ]] && [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]]; then
  MARIADB_INSTALLTWELVETHREE='n'
  MARIADB_INSTALLELEVENEIGHT='n'
  MARIADB_INSTALLELEVENFOUR='n'
  MARIADB_INSTALLTENELEVEN='n'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENFOUR='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENTWO='n'
elif [[ "$MARIADB_INSTALLTENELEVEN" = [yY] ]]; then
  MARIADB_INSTALLTWELVETHREE='n'
  MARIADB_INSTALLELEVENEIGHT='n'
  MARIADB_INSTALLELEVENFOUR='n'
  MARIADB_INSTALLTENSIX='n'
  MARIADB_INSTALLTENFIVE='n'
  MARIADB_INSTALLTENFOUR='n'
  MARIADB_INSTALLTENTHREE='n'
  MARIADB_INSTALLTENTWO='n'
fi

if [[ "$CENTOS_SIX" -eq '6' ]]; then
  # CentOS 6 has no systemd: always install and use the nginx init script
  SWITCH_NGINX_SYSTEMD='n'
fi

#########################################################
# PHP-FPM Mold Linker Auto-Detection for EL10
# Auto-enable mold linker for PHP-FPM on CENTOS_TEN=10 if mold is available
# Provides 30-50 seconds faster linking during PHP compilation
# Respects user override if PHP_LDMOLD already set in custom_config.inc
#########################################################
if [[ "$CENTOS_TEN" -eq '10' ]] && [[ -z "$PHP_LDMOLD" ]]; then
  if [[ -f /usr/bin/mold ]]; then
    PHP_LDMOLD='y'
  else
    PHP_LDMOLD='n'
  fi
elif [[ -z "$PHP_LDMOLD" ]]; then
  PHP_LDMOLD='n'  # Default disabled for EL7/8/9
fi

#########################################################
# PHP Custom RPM Usage Control for EL10
# Auto-enable RPM-based installation for libsodium/libargon2 on EL10
# Provides ~20-45 seconds faster installation vs source compilation
# Fallback to source compilation if RPM unavailable
# Respects user override if PHP_USE_CUSTOM_RPMS already set in custom_config.inc
# RPM packages: libsodium-custom, libargon2-custom
# Mirror location: https://parts.centminmod.com/centminmodparts/rpms/
#########################################################
if [[ "$CENTOS_TEN" -eq '10' ]] && [[ -z "$PHP_USE_CUSTOM_RPMS" ]]; then
  PHP_USE_CUSTOM_RPMS='y'  # Default enabled for EL10
elif [[ -z "$PHP_USE_CUSTOM_RPMS" ]]; then
  PHP_USE_CUSTOM_RPMS='n'  # Default disabled for EL7/8/9
fi

if [ -f "${CM_INSTALLDIR}/inc/z_custom.inc" ]; then
  if [ -f /usr/bin/dos2unix ]; then
    dos2unix -q "${CM_INSTALLDIR}/inc/z_custom.inc"
  fi
    source "${CM_INSTALLDIR}/inc/z_custom.inc"
    if [ -d "${CENTMINLOGDIR}" ]; then
        cat "${CM_INSTALLDIR}/inc/z_custom.inc" > "${CENTMINLOGDIR}/inc-zcustom-config-settings_${DT}.log"
    fi
fi

# tools/autoupdate.sh PHP rebuilds exist to apply Centmin Mod's PHP security
# patches, so they always run with PHP_PATCH='y' whatever custom_config.inc sets
if [[ "$CMM_AUTOUPDATE_RUN" = y && "$PHP_PATCH" != [yY] ]]; then
  echo "tools/autoupdate.sh run: using PHP_PATCH='y' (config set PHP_PATCH='${PHP_PATCH}')"
  PHP_PATCH='y'
fi

# GCC Toolset 16 opt-in: after custom_config.inc and z_custom.inc have loaded
gcc_toolset_select

if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
  OPENSSL_VERSION_CUSTOMCONFIG=$(awk -F "'" '/^OPENSSL_VERSION=/ {print $2}' "${CONFIGSCANBASE}/custom_config.inc")
  if [[ "${OPENSSL_VERSION}" = '1.1.0j' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0j' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0i' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0h' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0g' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0f' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0e' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0d' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0c' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0b' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0a' ]]; then
    # force old OpenSSL 1.1.0 branch versions to newer
    # 1.1.1 branch if detected as some folks hardcode override
    # OPENSSL_VERSION variable in /etc/centminmod/custom_config.inc
    # and forget to update them and over time they are out of sync
    # with OPENSSL_VERSION updated and set in centmin.sh
    #
    # also OpenSSL 1.1.0j seems to be failing Nginx compiles so this
    # is a workaround to jump to 1.1.1a working version for now
    OPENSSL_VERSION="$OPENSSL_VERSION_OLDOVERRIDE"
    OPENSSL_LINKFILE="openssl-${OPENSSL_VERSION}.tar.gz"
    OPENSSL_LINK="https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/${OPENSSL_LINKFILE}"

  fi
fi

# Determine the architecture
arch_detect=$(uname -m)
if [[ "$arch_detect" == "x86_64" ]]; then
  # Existing x86_64 code
  cpu_flags=$(grep -m1 -o -e 'avx512f' -e 'avx2' -e 'avx' /proc/cpuinfo | tr '\n' ' ')
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    check_cflags=$(/lib64/ld-linux-x86-64.so.2 --help | grep supported | awk '/x86-64/ {print $1}' | head -n1 | grep -E 'x86-64')
  else
    check_cflags=''
  fi
  # Determine the -march flag based on the CPU flags
  if [[ "$DEVTOOLSETELEVEN" = [yY] || "$DEVTOOLSETTWELVE" = [yY] || "$DEVTOOLSETTHIRTEEN" = [yY] || "$DEVTOOLSETFOURTEEN" = [yY] || "$DEVTOOLSETFIFTTEEN" = [yY] ]]; then
    if [[ $check_cflags == *'x86-64'* ]]; then
      march_flag="$check_cflags"
    elif [[ $cpu_flags == *'avx512f'* ]]; then
      march_flag='x86-64-v4'
    elif [[ $cpu_flags == *'avx2'* ]]; then
      march_flag='x86-64-v3'
    elif [[ $cpu_flags == *'sse4.1'* ]] || [[ $cpu_flags == *'sse4.2'* ]] || [[ $cpu_flags == *'ssse3'* ]]; then
      march_flag='x86-64-v2'
    else
      march_flag='x86-64'
    fi
  else
    march_flag='x86-64'
  fi
elif [[ "$arch_detect" == "aarch64" ]]; then
  # ARM64 specific code
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    # For AlmaLinux 8/9, we'll use /lib/ld-linux-aarch64.so.1
    check_cflags=$(/lib/ld-linux-aarch64.so.1 --help | grep supported | awk '/aarch64/ {print $1}' | head -n1)
  else
    check_cflags=''
  fi
  # Determine ARM features
  cpu_part=$(grep -m1 'CPU part' /proc/cpuinfo | awk '{print $4}')
  
  case "$cpu_part" in
    0xd04) march_flag='armv8-a' ;; # Cortex-A35
    0xd03) march_flag='armv8-a' ;; # Cortex-A53
    0xd07) march_flag='armv8-a' ;; # Cortex-A57
    0xd08) march_flag='armv8-a' ;; # Cortex-A72
    0xd09) march_flag='armv8-a' ;; # Cortex-A73
    0xd05) march_flag='armv8.2-a' ;; # Cortex-A55
    0xd06) march_flag='armv8.2-a' ;; # Cortex-A65
    0xd43) march_flag='armv8.2-a' ;; # Cortex-A65AE
    0xd0a) march_flag='armv8.2-a' ;; # Cortex-A75
    0xd0b) march_flag='armv8.2-a' ;; # Cortex-A76
    0xd0e) march_flag='armv8.2-a' ;; # Cortex-A76AE
    0xd0d) march_flag='armv8.2-a' ;; # Cortex-A77
    0xd41) march_flag='armv8.2-a' ;; # Cortex-A78
    0xd42) march_flag='armv8.2-a' ;; # Cortex-A78AE
    0xd4b) march_flag='armv8.2-a' ;; # Cortex-A78C
    0xd44) march_flag='armv8.2-a' ;; # Cortex-X1
    0xd4c) march_flag='armv8.2-a' ;; # Cortex-X1C
    0xd4a) march_flag='armv8.2-a' ;; # Neoverse-E1
    0xd0c) march_flag='armv8.2-a' ;; # Neoverse-N1
    0xd40) march_flag='armv8.4-a' ;; # Neoverse-V1
    0xd46) march_flag='armv9-a' ;; # Cortex-A510
    0xd47) march_flag='armv9-a' ;; # Cortex-A710
    0xd4d) march_flag='armv9-a' ;; # Cortex-A715
    0xd48) march_flag='armv9-a' ;; # Cortex-X2
    0xd4e) march_flag='armv9-a' ;; # Cortex-X3
    0xd49) march_flag='armv9-a' ;; # Neoverse-N2
    0xd4f) march_flag='armv9-a' ;; # Neoverse-V2
    0xd80) march_flag='armv9.2-a' ;; # Cortex-A520
    0xd81) march_flag='armv9.2-a' ;; # Cortex-A720
    0xd87) march_flag='armv9.2-a' ;; # Cortex-A725
    0xd85) march_flag='armv9.2-a' ;; # Cortex-A925
    0xd82) march_flag='armv9.2-a' ;; # Cortex-X4
    0xd8e) march_flag='armv9.2-a' ;; # Neoverse-N3
    0xd84) march_flag='armv9.2-a' ;; # Neoverse-V3
    *)
      # Fallback detection based on CPU features
      if grep -q 'ARMv9' /proc/cpuinfo; then
        if grep -q 'ARMv9.2' /proc/cpuinfo; then
          march_flag='armv9.2-a'
        else
          march_flag='armv9-a'
        fi
      elif grep -q 'ARMv8.6' /proc/cpuinfo; then
        march_flag='armv8.6-a'
      elif grep -q 'ARMv8.5' /proc/cpuinfo; then
        march_flag='armv8.5-a'
      elif grep -q 'ARMv8.4' /proc/cpuinfo; then
        march_flag='armv8.4-a'
      elif grep -q 'ARMv8.3' /proc/cpuinfo; then
        march_flag='armv8.3-a'
      elif grep -q 'ARMv8.2' /proc/cpuinfo; then
        march_flag='armv8.2-a'
      elif grep -q 'ARMv8.1' /proc/cpuinfo; then
        march_flag='armv8.1-a'
      else
        march_flag='armv8-a'
      fi
      ;;
  esac

  # Add common extensions
  march_flag+="+crc+crypto"

  # Check for NEON support (it's standard on aarch64, but we'll check anyway)
  if grep -q 'neon' /proc/cpuinfo; then
    march_flag+="+neon"
  fi

  # Check for SVE support and add if present
  if grep -q 'sve' /proc/cpuinfo; then
    march_flag+="+sve"
  fi
fi

if [[ "$INITIALINSTALL" = [yY] ]]; then
  echo
  echo "Detected architecture: $arch_detect"
  echo "CPU Part: $cpu_part"
  echo "Selected -march flag: $march_flag"
  echo
fi

if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
  AWS_LC_SWITCH='n'
fi
if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
  # give AWS-LC priority over quicTLS for HTTP/3 QUIC
  if [[ "$AWS_LC_SWITCH" = [yY] ]]; then
    # Lua modules build with AWS-LC via luanginx_module_fixes, which applies
    # the unmerged upstream AWS-LC compatibility patches
    OPENSSL_SYSTEM_USE='n'
    NGINX_QUIC_SUPPORT='n'
  elif [[ "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
    OPENSSL_SYSTEM_USE='n'
    AWS_LC_SWITCH='n'
  fi
fi

if [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
  VPS_GEOIPCHECK_V4='y'
  VPS_GEOIPCHECK_V3='n'
fi

if [[ "$MARCH_TARGETNATIVE" = [yY] ]]; then
  MARCH_TARGET='native'
else
  MARCH_TARGET="${march_flag}"
fi

if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
  WGET_VERSION=$WGET_VERSION_SEVEN
  WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
  WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"
fi
if [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  if [[ "$INITIALINSTALL" = [yY] ]]; then
    echo "EL${label_os_ver} Install Dependencies Start..."
  fi
  WGET_VERSION=$WGET_VERSION_EIGHT
  WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
  WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"

  # enable CentOS 8 PowerTools repo for -devel packages
  if [ "$(yum repolist powertools | grep -ow 'powertools')" ]; then
    reponame_powertools=powertools
  elif [ "$(yum repolist all | grep -ow 'ol8_codeready_builder')" ]; then
    reponame_powertools=ol8_codeready_builder
  elif [ "$(yum repolist all | grep -ow 'ol9_codeready_builder')" ]; then
    reponame_powertools=ol9_codeready_builder
  else
    reponame_powertools=PowerTools
  fi
  if [ ! -f /usr/bin/yum-config-manager ]; then
    yum -q -y install yum-utils tar
    yum-config-manager --enable $reponame_powertools
  elif [ -f /usr/bin/yum-config-manager ]; then
    yum-config-manager --enable $reponame_powertools
  fi

  if [[ "$CENTOS_EIGHT" -eq '8' && "$INITIALINSTALL" = [yY] ]]; then
    # disable native CentOS 8 AppStream repo based nginx, php & oracle mysql packages
    yum -q -y module disable nginx mariadb mysql php redis:5 composer
  elif [[ "$CENTOS_NINE" -eq '9' && "$INITIALINSTALL" = [yY] ]]; then
    # disable native CentOS 8 AppStream repo based nginx, php & oracle mysql packages
    yum -q -y module disable nginx mariadb mysql php redis:5 composer
  fi

  # install missing dependencies specific to CentOS 8
  # for csf firewall installs
  if [ ! -f /usr/share/perl5/vendor_perl/Math/BigInt.pm ]; then
    yum -q -y install perl-Math-BigInt
  fi
fi

if [[ "$CENTOS_TEN" -eq '10' && "$DEVTOOLSETTHIRTEEN" = [yY] && "$DEVTOOLSETTWELVE" = [yY] && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTHIRTEEN='n'
  DEVTOOLSETTWELVE='n'
  DEVTOOLSETELEVEN='n'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [nN] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_TEN" -eq '10' && "$DEVTOOLSETTHIRTEEN" = [yY] && "$DEVTOOLSETTWELVE" = [yY] && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTHIRTEEN='n'
  DEVTOOLSETTWELVE='n'
  DEVTOOLSETELEVEN='n'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [nN] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_NINE" -eq '9' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [nN] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [nN] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_EIGHT" -eq '8' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [nN] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [yY] && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETELEVEN='y'
  DEVTOOLSETTEN='n'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [nN] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETTEN" = [yY] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETTEN='y'
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [nN] && "$DEVTOOLSETTEN" = [nN] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [nN] ]]; then
  DEVTOOLSETNINE='y'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [nN] && "$DEVTOOLSETTEN" = [nN] && "$DEVTOOLSETNINE" = [yY] && "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETNINE='y'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [nN] && "$DEVTOOLSETTEN" = [nN] && "$DEVTOOLSETNINE" = [nN] && "$DEVTOOLSETEIGHT" = [yY] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='y'
  DEVTOOLSETSEVEN='n'
elif [[ "$CENTOS_SEVEN" -eq '7' && "$DEVTOOLSETELEVEN" = [nN] && "$DEVTOOLSETTEN" = [nN] && "$DEVTOOLSETNINE" = [nN] && "$DEVTOOLSETEIGHT" = [nN] && "$DEVTOOLSETSEVEN" = [yY] ]]; then
  DEVTOOLSETNINE='n'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='y'
elif [[ "$CENTOS_SIX" -eq '6' ]]; then
  # CentOS 6 EOL SCL repos no longer work so use newest devtoolset GCC already installed
  # and put it first in PATH as system GCC 4.4.7 can't build current dependency flags
  DEVTOOLSETELEVEN='n'
  DEVTOOLSETTEN='n'
  if [[ -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
    DEVTOOLSETNINE='y'
    DEVTOOLSETEIGHT='n'
    DEVTOOLSETSEVEN='n'
    export PATH="/opt/rh/devtoolset-9/root/usr/bin:$PATH"
  elif [[ -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
    DEVTOOLSETNINE='n'
    DEVTOOLSETEIGHT='y'
    DEVTOOLSETSEVEN='n'
    export PATH="/opt/rh/devtoolset-8/root/usr/bin:$PATH"
  elif [[ -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
    DEVTOOLSETNINE='n'
    DEVTOOLSETEIGHT='n'
    DEVTOOLSETSEVEN='y'
    export PATH="/opt/rh/devtoolset-7/root/usr/bin:$PATH"
  fi
  # devtoolset binutils on CentOS 6 have no lib/bfd-plugins, so ar and ranlib can't index
  # -flto objects and LTO links against static libraries (nginx's OpenSSL) fail with
  # undefined references: link the devtoolset GCC's LTO plugin there
  el6_lto_plugin=$(gcc -print-prog-name=liblto_plugin.so 2>/dev/null)
  if [[ "$el6_lto_plugin" = /opt/rh/devtoolset-*/liblto_plugin.so && -f "$el6_lto_plugin" ]]; then
    el6_bfd_plugins="${el6_lto_plugin%%/usr/*}/usr/lib/bfd-plugins"
    if [[ ! -e "$el6_bfd_plugins/liblto_plugin.so" ]]; then
      mkdir -p "$el6_bfd_plugins"
      ln -s "$el6_lto_plugin" "$el6_bfd_plugins/liblto_plugin.so"
    fi
  fi
fi

if [[ "$CENTOS_SIX" -eq '6' && "$BORINGSSL_SWITCH" = [yY] ]]; then
  # centos 6 gcc 4.4.7 too low for boringssl compiles so need
  # devtoolset-8 gcc 8.3.1+ compiler
  DEVTOOLSETNINE='y'
  DEVTOOLSETEIGHT='n'
  DEVTOOLSETSEVEN='n'
  CRYPTO_DEVTOOLSETGCC='y'
fi

if [[ "$LIBRESSL_SWITCH" = [yY] ]]; then
  # don't use system OpenSSL for Nginx
  OPENSSL_SYSTEM_USE='n'
  ORESTY_LUASTREAM='n'
  ORESTY_LUANGINX='n'
elif [[ "$BORINGSSL_SWITCH" = [yY] ]]; then
  # don't use system OpenSSL for Nginx
  OPENSSL_SYSTEM_USE='n'
elif [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
  OPENSSL_SYSTEM_USE='n'
fi

# ensure if ORESTY_LUANGINX is enabled, that the other required
# Openresty modules are enabled if folks forget to enable them
if [[ "$ORESTY_LUANGINX" = [yY] ]]; then
    NGINX_OPENRESTY='y'
    LIBRESSL_SWITCH='n'
fi

if [[ "$NGINX_OPENRESTY" = [nN] ]]; then
  # ensure openresty modules are installed as some are 
  # no longer optional and required for Centmin Mod 
  # nginx functionality i.e. wordpress caching configurations
  NGINX_OPENRESTY='y'
fi

if [[ "$NGINX_VIDEO" = [yY] ]]; then
  # variable to control all Nginx video/streaming related nginx
  # modules
  NGINX_SLICE='y'
  NGINX_RTMP='y'
  NGINX_FLV='y'
  NGINX_MP4='y'
fi

if [[ "$(uname -m)" = 'x86_64' ]]; then
  if [[ "$CENTOS_SIX" = '6' || "$CENTOS_SEVEN" = '7' ]] && [ ! "$(grep -w 'exclude' /etc/yum.conf)" ]; then
ex -s /etc/yum.conf << EOF
:/plugins=1/
:a
exclude=*.i386 *.i586 *.i686
.
:w
:q
EOF
  elif [[ "$CENTOS_EIGHT" = '8' ]] && [ ! "$(grep -w 'exclude' /etc/yum.conf)" ]; then
ex -s /etc/yum.conf << EOF
:/best=True/
:a
exclude=*.i686
.
:w
:q
EOF
  elif [[ "$CENTOS_NINE" = '9' ]] && [ ! "$(grep -w 'exclude' /etc/yum.conf)" ]; then
ex -s /etc/yum.conf << EOF
:/best=True/
:a
exclude=*.i686
.
:w
:q
EOF
  fi
fi

if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$DNF_ENABLE" = [yY] ]]; then
  if [[ $(rpm -q epel-release >/dev/null 2>&1; echo $?) != '0' ]]; then
    yum -y -q install epel-release
    yum clean all
  fi
  if [[ "$DNF_COPR" = [yY] ]]; then
cat > "/etc/yum.repos.d/dnf-centos.repo" <<EOF
[dnf-centos]
name=Copr repo for dnf-centos owned by @rpm-software-management
baseurl=https://copr-be.cloud.fedoraproject.org/results/@rpm-software-management/dnf-centos/epel-7-\$basearch/
skip_if_unavailable=True
gpgcheck=1
gpgkey=https://copr-be.cloud.fedoraproject.org/results/@rpm-software-management/dnf-centos/pubkey.gpg
enabled=1
enabled_metadata=1
EOF
  fi
  if [[ ! -f /usr/bin/dnf ]]; then
    yum -y -q install dnf
    dnf clean all
  fi
  if [ ! "$(grep -w 'exclude' /etc/dnf/dnf.conf)" ]; then
    echo "excludepkgs=*.i386 *.i586 *.i686" >> /etc/dnf/dnf.conf
  fi
  if [ ! "$(grep -w 'fastestmirror=true' /etc/dnf/dnf.conf)" ]; then
    echo "fastestmirror=true" >> /etc/dnf/dnf.conf
  fi
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
      sed -i 's|enabled .*|enabled = 0|g' /etc/yum.repos.d/rpmforge.repo
      DISABLEREPO_DNF=' --disablerepo=rpmforge'
      YUMDNFBIN="dnf${DISABLEREPO_DNF}"
  else
      DISABLEREPO_DNF=""
      YUMDNFBIN='dnf'
  fi
else
  YUMDNFBIN='yum'
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    DISABLEREPO_DNF=' --disablerepo=rpmforge'
  else
    DISABLEREPO_DNF=""
  fi
fi

if [ ! -f /usr/bin/sar ]; then
  time $YUMDNFBIN -y -q install sysstat${DISABLEREPO_DNF}
  if [[ "$(uname -m)" = 'x86_64' || "$(uname -m)" = 'aarch64' ]]; then
    SARCALL='/usr/lib64/sa/sa1'
  else
    SARCALL='/usr/lib/sa/sa1'
  fi
  if [[ "$CENTOS_SIX" = '6' ]]; then
    sed -i 's|10|5|g' /etc/cron.d/sysstat
    # per-minute sar cron only during initial install, installer removes it at the end
    if [[ "$INITIALINSTALL" != [yY] && -f /etc/cron.d/cmsar ]]; then
      rm -f /etc/cron.d/cmsar
    fi
    service sysstat restart
    chkconfig sysstat on
  elif [[ "$CENTOS_SEVEN" = '7' ]]; then
    sed -i 's|10|5|g' /etc/cron.d/sysstat
    # per-minute sar cron only during initial install, installer removes it at the end
    if [[ "$INITIALINSTALL" != [yY] && -f /etc/cron.d/cmsar ]]; then
      rm -f /etc/cron.d/cmsar
    fi
    systemctl restart sysstat.service
    systemctl enable sysstat.service
  elif [[ "$CENTOS_EIGHT" = '8' ]]; then
    sed -i 's|10|5|g' /usr/lib/systemd/system/sysstat-collect.timer
    #if [ -d /etc/cron.d ]; then
    #  echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
    #fi
    systemctl daemon-reload
    systemctl restart sysstat.service
    systemctl enable sysstat.service
  elif [[ "$CENTOS_NINE" = '9' ]]; then
    sed -i 's|10|5|g' /usr/lib/systemd/system/sysstat-collect.timer
    #if [ -d /etc/cron.d ]; then
    #  echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
    #fi
    systemctl daemon-reload
    systemctl restart sysstat.service
    systemctl enable sysstat.service
  elif [[ "$CENTOS_TEN" = '10' ]]; then
    sed -i 's|10|5|g' /usr/lib/systemd/system/sysstat-collect.timer
    #if [ -d /etc/cron.d ]; then
    #  echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
    #fi
    systemctl daemon-reload
    systemctl restart sysstat.service
    systemctl enable sysstat.service
  fi
elif [ -f /usr/bin/sar ]; then
  if [[ "$(uname -m)" = 'x86_64' || "$(uname -m)" = 'aarch64' ]]; then
    SARCALL='/usr/lib64/sa/sa1'
  else
    SARCALL='/usr/lib/sa/sa1'
  fi
  if [[ "$CENTOS_SIX" = '6' ]]; then
    sed -i 's|10|5|g' /etc/cron.d/sysstat
    # per-minute sar cron only during initial install, installer removes it at the end
    if [[ "$INITIALINSTALL" != [yY] && -f /etc/cron.d/cmsar ]]; then
      rm -f /etc/cron.d/cmsar
    fi
    service sysstat restart
    chkconfig sysstat on
  elif [[ "$CENTOS_SEVEN" = '7' ]]; then
    sed -i 's|10|5|g' /etc/cron.d/sysstat
    # per-minute sar cron only during initial install, installer removes it at the end
    if [[ "$INITIALINSTALL" != [yY] && -f /etc/cron.d/cmsar ]]; then
      rm -f /etc/cron.d/cmsar
    fi
    systemctl restart sysstat.service
    systemctl enable sysstat.service
  elif [[ "$CENTOS_EIGHT" = '8' ]]; then
    sed -i 's|10|5|g' /usr/lib/systemd/system/sysstat-collect.timer
    #if [ -d /etc/cron.d ]; then
    #  echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
    #fi
    systemctl daemon-reload
    systemctl restart sysstat.service
    systemctl enable sysstat.service
  elif [[ "$CENTOS_NINE" = '9' ]]; then
    sed -i 's|10|5|g' /usr/lib/systemd/system/sysstat-collect.timer
    #if [ -d /etc/cron.d ]; then
    #  echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
    #fi
    systemctl daemon-reload
    systemctl restart sysstat.service
    systemctl enable sysstat.service
  elif [[ "$CENTOS_TEN" = '10' ]]; then
    sed -i 's|10|5|g' /usr/lib/systemd/system/sysstat-collect.timer
    #if [ -d /etc/cron.d ]; then
    #  echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
    #fi
    systemctl daemon-reload
    systemctl restart sysstat.service
    systemctl enable sysstat.service
  fi
fi

# after the last step of a start that changes files
flush_start_changes

# function checks if persistent config file has low mem variable enabled
# LOWMEM_INSTALL='y'
# checkfor_lowmem
###############################################################
# FUNCTIONS

if [[ "$CENTOS_TEN" -eq 10 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP="axel${ipv_forceopt_wget}"
    WGETRETRY=''
elif [[ "$CENTOS_NINE" -eq 9 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP="axel${ipv_forceopt_wget}"
    WGETRETRY=''
elif [[ "$CENTOS_EIGHT" -eq 8 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP="axel${ipv_forceopt_wget}"
    WGETRETRY=''
elif [[ "$CENTOS_SEVEN" -eq 7 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP="axel${ipv_forceopt_wget}"
    WGETRETRY=''
elif [[ "$CENTOS_SIX" -eq 6 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP='axel'
    WGETRETRY=''
else
    DOWNLOADAPP="wget ${WGETOPT} --progress=bar"
    WGETRETRY='--tries=3'
fi

sar_call() {
  $SARCALL 1 1
}

download_cmd() {
  HTTPS_AXELCHECK=$(echo "$1" |awk -F '://' '{print $1}')
  if [[ "$(curl -${ipv_forceopt}Isv $1 2>&1 | grep -E 'ECDSA')" ]]; then
    # axel doesn't natively support ECC 256bit ssl certs
    # with ECDSA ciphers due to CentOS system OpenSSL 1.0.2e
    echo "ECDSA SSL Cipher BASED HTTPS detected, switching from axel to wget"
    DOWNLOADAPP="wget ${WGETOPT}"
    WGETRETRY='--tries=3'
  elif [[ "$CENTOS_SIX" = '6' && "$HTTPS_AXELCHECK" = 'https' ]]; then
    echo "CentOS 6 Axel fallback to wget for HTTPS download"
    DOWNLOADAPP="wget ${WGETOPT}"
    WGETRETRY='--tries=3'
  fi
  $DOWNLOADAPP $1 $2 $3 $4
}

# if [ "${ARCH_OVERRIDE}" != '' ]
# then
#     ARCH=${ARCH_OVERRIDE}
# else
#     if [ ${MACHINE_TYPE} == 'x86_64' ];
#     then
#         ARCH='x86_64'
#         MDB_ARCH='amd64'
#     else
#         ARCH='i386'
#     fi
# fi

ASK () {
keystroke=''
while [[ "$keystroke" != [yYnN] ]]
do
    $ASKCMD "$1" keystroke
    echo "$keystroke";
done

key=$(echo $keystroke)
}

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
echo -e "$color$message" ; $Reset 2>/dev/null
return 0
}

###
unsetramdisk() {
    if [[ "$RAMDISKTMPFS" = [yY] && "$TMPFSENABLED" = '1' ]]; then
        echo
        cecho "unmount $DIR_TMP tmpfs ramdisk & copy back to disk" $boldyellow
        mkdir -p "${DIR_TMP}_disk"
        \cp -R ${DIR_TMP}/* "${DIR_TMP}_disk"
        # ls -lah "${DIR_TMP}_disk"
        # diff -qr ${DIR_TMP} ${DIR_TMP}_disk
        cmservice nginx stop
        cmservice php-fpm stop
        cmservice memcached stop
        sleep 4
        # lsof | grep /svr-setup
        umount -l "${DIR_TMP}"
        cmservice nginx start
        cmservice php-fpm start
        cmservice memcached start
        mkdir -p "${DIR_TMP}"
        \cp -R ${DIR_TMP}_disk/* "${DIR_TMP}"
        # ls -lahrt "${DIR_TMP}"
        rm -rf "${DIR_TMP}_disk"
        df -hT
        cecho "unmounted $DIR_TMP tmpfs ramdisk" $boldyellow
    fi
}
###
# allocate the /tmp loop image of $1 KiB: fallocate is instant on ext4/XFS,
# dd fallback where it is unsupported or short (e.g. OpenVZ simfs, ext3)
create_tmp_image() {
  local kib="$1" img=/home/usertmp_donotdelete
  rm -f "$img"
  if ! fallocate -l "$((kib * 1024))" "$img" 2>/dev/null || [[ "$(stat -c %s "$img" 2>/dev/null)" != "$((kib * 1024))" ]]; then
    rm -f "$img"
    dd if=/dev/zero of="$img" bs=1024 count="$kib"
  fi
}

create_loopmount() {
  mnt_options="$1"
  fs_type="$2" # Filesystem type argument

  if [[ "$CENTOS_SIX" = '6' ]]; then
    # CentOS 6 has no systemd: mount /tmp at boot from /etc/fstab instead
    read -r loop_opts loop_src loop_dst <<< "$mnt_options"
    if ! grep -qE "^[^#]*[[:space:]]${loop_dst}[[:space:]]" /etc/fstab; then
      echo "$loop_src $loop_dst $fs_type $loop_opts 0 0" >> /etc/fstab
    fi
    return
  fi

  # Create the mount-loop.sh script
cat > /usr/local/bin/mount-loop.sh <<EOF
#!/bin/bash
mount -t $fs_type -o $mnt_options
EOF

  # Make the script executable
  chmod +x /usr/local/bin/mount-loop.sh

  # Create the mount-loop.service file
  cat > /etc/systemd/system/mount-loop.service <<EOF
[Unit]
Description=Mount loop device for /tmp
# mount /tmp before sysinit.target and systemd-tmpfiles-setup so ordinary
# PrivateTmp= services (chronyd, php-fpm, postfix etc) do not start while
# /tmp is being replaced underneath them
# https://community.centminmod.com/threads/29603/
DefaultDependencies=no
Requires=local-fs.target
After=local-fs.target
Before=systemd-tmpfiles-setup.service sysinit.target shutdown.target
Conflicts=shutdown.target

[Service]
Type=oneshot
ExecStart=/usr/local/bin/mount-loop.sh
ExecStop=/usr/bin/umount /tmp
RemainAfterExit=yes

[Install]
WantedBy=sysinit.target
EOF

  # Enable the new systemd service
  systemctl enable mount-loop.service
}

###
funct_centmininstall() {
    INITIALINSTALL='y'
    export INITIALINSTALL='y'

#check centmin install previously

run_once() {
# If OpenVZ user add user/group 500 - else various folders and devices will end up with an odd user/group name for some reason
if [ -f /proc/user_beancounters ];
then
    groupadd 500
    useradd -g 500 -s /sbin/nologin -M 500
fi

#ASK "Would you like to update any pre-installed software? (Recommended) [y/n] "
#if [[ "$key" = [yY] ]];
#then
#    echo "Let's do that then..."
#    ${YUMDNFBIN}${CACHESKIP} -q clean all
#    ${YUMDNFBIN}${CACHESKIP} -y update glibc\*
#    ${YUMDNFBIN}${CACHESKIP} -y update yum\* rpm\* python\*
#    ${YUMDNFBIN}${CACHESKIP} -q clean all
#    ${YUMDNFBIN}${CACHESKIP} -y update
#fi

if [ ${ARCH} == 'x86_64' ];
then
  if [ "$UNATTENDED" == 'n' ]; then
        ASK "Would you like to exclude installation of 32bit Yum packages? (Recommended for 64bit CentOS) [y/n] "
  else
     key='y'
  fi #unattended
    if [[ "$key" = [yY] ]];
    then
        \cp -f /etc/yum.conf /etc/yum.bak

        echo "removing any i686 packages installed by default"
        yum -y remove \*.i686

if [ ! "$(grep -w 'exclude' /etc/yum.conf)" ]; then
ex -s /etc/yum.conf << EOF
:/plugins=1/
:a
exclude=*.i386 *.i586 *.i686
.
:w
:q
EOF
fi
        echo "Your origional yum configuration has been backed up to /etc/yum.bak"
    else
        rm -rf "$CUR_DIR/config/yum"
    fi
fi

  if [ "$UNATTENDED" == 'n' ]; then
ASK "Would you like to secure /tmp and /var/tmp? (Highly recommended) [y/n] "   
  else
  key='y'
  fi #unattended
{
if [[ "$key" = [yY] ]]; then
echo "Centmin Mod secure /tmp # `date`"
  echo "*************************************************"
  cecho "* Secured /tmp and /var/tmp" $boldgreen
  echo "*************************************************"

# account for /home free disk space as well
if [[ "$CENTOS_SEVEN" = '7' ]]; then
    HOME_DFSIZE=$(df --output=avail /home | tail -1)
else
    # df output double check as the partition label name might be long
    # enough to push the output to a 2nd line of text which would alter
    # the column number where free disk space is reported from 4th to 3rd
    # column so need to check for this
    CHECK_DFSIZEFORMAT=$(df /home | tail -1 | awk '{print $4}' | grep '\%' >/dev/null 2>&1; echo $?)
    if [[ "$CHECK_DFSIZEFORMAT" = '0' ]]; then
        HOME_DFSIZE=$(df /home | tail -1 | awk '{print $3}')
    else
        HOME_DFSIZE=$(df /home | tail -1 | awk '{print $4}')
    fi
fi

# centos 7 + openvz /tmp workaround
if [[ -f /proc/user_beancounters && "$CENTOS_SEVEN" = '7' ]]; then
    echo "CentOS 7 Setup /tmp"
    echo "CentOS 7 + OpenVZ virtualisation detected"
    systemctl is-enabled tmp.mount

## leave CentOS 7 + OpenVZ systems /tmp mounted on disk in ##
## partition / ##
# systemctl enable tmp.mount
# systemctl is-enabled tmp.mount

## leave CentOS 7 + OpenVZ system's /tmp mounted in memory via
## tmpfs as CentOS 7 requires more memory installed, so most of
## the time, you would have sufficient memory at least for /tmp
## on ramdisk tmpfs unlike when CentOS 6 32bit systems can use 
## 256MB to 512MB memory and end up with too small a ramdisk tmpfs
## /tmp mount
# 
# rm -rf /tmp
# mkdir -p /tmp
# mount -t tmpfs -o rw,noexec,nodev,nosuid tmpfs /tmp
# chmod 1777 /tmp
# echo "tmpfs /tmp tmpfs rw,noexec,nosuid 0 0" >> /etc/fstab
# rm -rf /var/tmp
# ln -s /tmp /var/tmp
# mount -o remount /tmp
elif [[ ! -f /proc/user_beancounters && "$CENTOS_SEVEN" = '7' && "$CHECK_LXD" != [yY] ]]; then
    echo "CentOS 7 Setup /tmp"
    echo "CentOS 7 + non-OpenVZ virtualisation detected"
    systemctl is-enabled tmp.mount

    # only mount /tmp on tmpfs if CentOS system
    # total memory size is greater than ~15.25GB
    # will give /tmp a size equal to 1/2 total memory
    if [[ "$TOTALMEM" -ge '16000001' ]]; then
       cp -ar /tmp /tmp_backup
       #rm -rf /tmp
       #mkdir -p /tmp
       mount -t tmpfs -o rw,noexec,nodev,nosuid tmpfs /tmp
       chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
       echo "tmpfs /tmp tmpfs rw,noexec,nosuid 0 0" >> /etc/fstab
       rm -rf /tmp_backup
    elif [[ "$TOTALMEM" -ge '8100001' || "$TOTALMEM" -lt '16000000' ]]; then
       # set on disk non-tmpfs /tmp to 6GB size
       # if total memory is between 2GB and <8GB
       cp -ar /tmp /tmp_backup
       # rm -rf /tmp
       if [[ "$HOME_DFSIZE" -le '15750000' ]]; then
        create_tmp_image 1048576
       elif [[ "$HOME_DFSIZE" -gt '15750001' && "$HOME_DFSIZE" -le '20999000' ]]; then
        create_tmp_image 2097152
       else
        create_tmp_image 6291456
       fi
       echo Y | mkfs.ext4 /home/usertmp_donotdelete
       # mkdir -p /tmp
       mount -t ext4 -o loop,rw,noexec,nodev,nosuid /home/usertmp_donotdelete /tmp
       chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
       create_loopmount "loop,rw,noexec,nosuid /home/usertmp_donotdelete /tmp" ext4
       rm -rf /tmp_backup
    elif [[ "$TOTALMEM" -ge '2050061' || "$TOTALMEM" -lt '8100000' ]]; then
       # set on disk non-tmpfs /tmp to 4GB size
       # if total memory is between 2GB and <8GB
       cp -ar /tmp /tmp_backup
       # rm -rf /tmp
       if [[ "$HOME_DFSIZE" -le '15750000' ]]; then
        create_tmp_image 1048576
       elif [[ "$HOME_DFSIZE" -gt '15750001' && "$HOME_DFSIZE" -le '20999000' ]]; then
        create_tmp_image 2097152
       else
        create_tmp_image 4194304
       fi
       echo Y | mkfs.ext4 /home/usertmp_donotdelete
       # mkdir -p /tmp
       mount -t ext4 -o loop,rw,noexec,nodev,nosuid /home/usertmp_donotdelete /tmp
       chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
       create_loopmount "loop,rw,noexec,nosuid /home/usertmp_donotdelete /tmp" ext4
       rm -rf /tmp_backup
    elif [[ "$TOTALMEM" -ge '1153434' || "$TOTALMEM" -lt '2050060' ]]; then
       # set on disk non-tmpfs /tmp to 2GB size
       # if total memory is between 1.1-2GB
       cp -ar /tmp /tmp_backup
       # rm -rf /tmp
       if [[ "$HOME_DFSIZE" -le '15750000' ]]; then
        create_tmp_image 1048576
       elif [[ "$HOME_DFSIZE" -gt '15750001' && "$HOME_DFSIZE" -le '20999000' ]]; then
        create_tmp_image 2097152
       else
        create_tmp_image 3000000
       fi
       echo Y | mkfs.ext4 /home/usertmp_donotdelete
       # mkdir -p /tmp
       mount -t ext4 -o loop,rw,noexec,nodev,nosuid /home/usertmp_donotdelete /tmp
       chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
       create_loopmount "loop,rw,noexec,nosuid /home/usertmp_donotdelete /tmp" ext4
       rm -rf /tmp_backup
    elif [[ "$TOTALMEM" -le '1153433' ]]; then
       # set on disk non-tmpfs /tmp to 1GB size
       # if total memory is <1.1GB
       cp -ar /tmp /tmp_backup
       # rm -rf /tmp
       if [[ "$HOME_DFSIZE" -le '15750000' ]]; then
        create_tmp_image 1048576
       elif [[ "$HOME_DFSIZE" -gt '15750001' && "$HOME_DFSIZE" -le '20999000' ]]; then
        create_tmp_image 2097152
       else
        create_tmp_image 3000000
       fi
       echo Y | mkfs.ext4 /home/usertmp_donotdelete
       # mkdir -p /tmp
       mount -t ext4 -o loop,rw,noexec,nodev,nosuid /home/usertmp_donotdelete /tmp
       chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
       create_loopmount "loop,rw,noexec,nosuid /home/usertmp_donotdelete /tmp" ext4
       rm -rf /tmp_backup
    fi
elif [[ ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] ]]; then

    # TOTALMEM=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
    CURRENT_TMPSIZE=$(df -P /tmp | awk '/tmp/ {print $3}')

    # only mount /tmp on tmpfs if CentOS system
    # total memory size is greater than ~7.72GB
    # will give /tmp a size equal to 1/2 total memory
    if [[ "$TOTALMEM" -ge '8100001' ]]; then
     cp -ar /tmp /tmp_backup
       rm -rf /tmp
     mkdir -p /tmp
     mount -t tmpfs -o rw,noexec,nodev,nosuid tmpfs /tmp
     chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
     create_loopmount "rw,noexec,nosuid tmpfs /tmp" tmpfs
       rm -rf /tmp_backup
    elif [[ "$TOTALMEM" -ge '2050061' && "$TOTALMEM" -lt '8100001' ]]; then
       # set on disk non-tmpfs /tmp to 4GB size
       # if total memory is between 2GB and <8GB
       cp -ar /tmp /tmp_backup
       rm -rf /tmp
       if [[ "$HOME_DFSIZE" -le '15750000' ]]; then
        create_tmp_image 1048576
       elif [[ "$HOME_DFSIZE" -gt '15750001' && "$HOME_DFSIZE" -le '20999000' ]]; then
        create_tmp_image 2097152
       else
        create_tmp_image 4194304
       fi
       echo Y | mkfs.ext4 /home/usertmp_donotdelete
       mkdir -p /tmp
       mount -t ext4 -o loop,rw,noexec,nodev,nosuid /home/usertmp_donotdelete /tmp
       chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
       create_loopmount "loop,rw,noexec,nosuid /home/usertmp_donotdelete /tmp" ext4
       rm -rf /tmp_backup
    elif [[ "$TOTALMEM" -ge '1153434' && "$TOTALMEM" -lt '2050061' ]]; then
       # set on disk non-tmpfs /tmp to 2GB size
       # if total memory is between 1.1-2GB
       cp -ar /tmp /tmp_backup
       rm -rf /tmp
       if [[ "$HOME_DFSIZE" -le '15750000' ]]; then
        create_tmp_image 1048576
       elif [[ "$HOME_DFSIZE" -gt '15750001' && "$HOME_DFSIZE" -le '20999000' ]]; then
        create_tmp_image 2097152
       else
        create_tmp_image 3000000
       fi
       echo Y | mkfs.ext4 /home/usertmp_donotdelete
       mkdir -p /tmp
       mount -t ext4 -o loop,rw,noexec,nodev,nosuid /home/usertmp_donotdelete /tmp
       chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
       create_loopmount "loop,rw,noexec,nosuid /home/usertmp_donotdelete /tmp" ext4
       rm -rf /tmp_backup
    elif [[ "$TOTALMEM" -le '1153433' ]]; then
       # set on disk non-tmpfs /tmp to 1GB size
       # if total memory is <1.1GB
       cp -ar /tmp /tmp_backup
       rm -rf /tmp
       if [[ "$HOME_DFSIZE" -le '15750000' ]]; then
        create_tmp_image 1048576
       elif [[ "$HOME_DFSIZE" -gt '15750001' && "$HOME_DFSIZE" -le '20999000' ]]; then
        create_tmp_image 2097152
       else
        create_tmp_image 3000000
       fi
       echo Y | mkfs.ext4 /home/usertmp_donotdelete
       mkdir -p /tmp
       mount -t ext4 -o loop,rw,noexec,nodev,nosuid /home/usertmp_donotdelete /tmp
       chmod 1777 /tmp
       cp -ar /tmp_backup/* /tmp
       create_loopmount "loop,rw,noexec,nosuid /home/usertmp_donotdelete /tmp" ext4
       rm -rf /tmp_backup
    fi
fi # centos 7 + openvz /tmp workaround
fi
} 2>&1 | tee "${CENTMINLOGDIR}/securedtmp.log"

#questions

#yuminstall

  if [ "$UNATTENDED" == 'n' ]; then
ASK "Would you like to set the server localtime? [y/n] "  
  else
  key='y'
  fi #unattended 
if [[ "$key" = [yY] ]];
then
    echo "*************************************************"
    cecho "* Setting preferred localtime for VPS" $boldgreen
    echo "*************************************************"
    if [[ "$CENTOS_SIX" = '6' ]]; then
        rm -f /etc/localtime
        ln -s "/usr/share/zoneinfo/$ZONEINFO" /etc/localtime
    elif [[ "$CENTOS_SEVEN" = '7' ]]; then
        timedatectl set-timezone "$ZONEINFO"
    fi
    echo "Current date & time for the zone you selected is:"
    date
fi
}

# END FUNCTIONS
################################################################
# SCRIPT START
#
# clear
cecho "**********************************************************************" $boldyellow
cecho "* Centmin Mod Nginx, MariaDB MySQL, PHP & DNS Install script for CentOS" $boldgreen
cecho "* Version: $SCRIPT_VERSION - Date: $SCRIPT_DATE" $boldgreen
cecho "* $COPYRIGHT $SCRIPT_MODIFICATION_AUTHOR" $boldgreen
cecho "**********************************************************************" $boldyellow
echo " "
cecho "This software comes with no warranty of any kind. You are free to use" $boldyellow
cecho "it for both personal and commercial use as licensed under the GPL." $boldyellow
echo " "
cecho "Please read the included readme.txt before using this script." $boldmagenta
echo " "
  if [ "$UNATTENDED" == 'n' ]; then
ASK "Would you like to continue? [y/n] "   
if [[ "$key" = [nN] ]];
then
    exit 0
fi
  fi #unattended 

# Set LIBDIR
if [ ${ARCH} == 'x86_64' ];
then
    LIBDIR='lib64'
else
    LIBDIR='lib'
fi

#DIR_TMP="/svr-setup"
#if [ -a "$DIR_TMP" ];
#then
# ASK "It seems that you have run this script before, would you like to start from after setting the timezone? [y/n] "
# if [[ "$key" = [nN] ]];
# then
#   run_once
# fi
#else
# mkdir $DIR_TMP
# run_once
#fi

if [ ! -f "${DIR_TMP}/securedtmp.log" ]; then
run_once
fi

if [ -f /proc/user_beancounters ]; then
    cecho "OpenVZ system detected, NTP not installed" $boldgreen
elif [[ "$CHECK_LXD" = [yY] ]]; then
    cecho "LXC/LXD container system detected, NTP not installed" $boldgreen
else
    if [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]] && [ ! -f /sbin/chronyd ]; then
        echo
        time $YUMDNFBIN -y install chrony
        systemctl start chronyd
        systemctl enable chronyd
        systemctl status chronyd --no-pager
        echo "current chrony ntp servers"
        chronyc sources
    fi
    if [[ "$CENTOS_SEVEN" = '7' && "$NTP_INSTALL" = [yY] ]]; then
        echo "*************************************************"
        cecho "* Installing NTP (and syncing time)" $boldgreen
        echo "*************************************************"
        if [ ! -f /usr/sbin/ntpd ]; then
            ${YUMDNFBIN}${CACHESKIP} -y install ntp
            chkconfig --levels 235 ntpd on
        fi
        # skip re-running this routine if custom logfile already set i.e.
        # in curl installer installs it's already configured so doesn't
        # need to be re-run again
        if [[ -z "$(grep 'logfile' /etc/ntp.conf)" && -f /etc/ntp.conf ]]; then
        if [[ -z "$(grep 'logfile' /etc/ntp.conf)" ]]; then
            echo "logfile /var/log/ntpd.log" >> /etc/ntp.conf
            ls -lahrt /var/log | grep 'ntpd.log'
        fi
        echo "current ntp servers"
        NTPSERVERS=$(awk '/server / {print $2}' /etc/ntp.conf | grep ntp.org | sort -r)
        for s in $NTPSERVERS; do
            echo -ne "\n$s test connectivity: "
            if [[ "$(echo | nc -u -w1 $s 53 >/dev/null 2>&1 ;echo $?)" = '0' ]]; then
            echo " ok"
            else
            echo " error"
            fi
            ntpdate -q $s | tail -1
            if [[ -f /etc/ntp/step-tickers && -z "$(grep $s /etc/ntp/step-tickers )" ]]; then
            echo "$s" >> /etc/ntp/step-tickers
            fi
        done
        if [ -f /etc/ntp/step-tickers ]; then
            echo -e "\nsetup /etc/ntp/step-tickers server list\n"
            cat /etc/ntp/step-tickers
        fi
        service ntpd restart >/dev/null 2>&1
        echo -e "\ncheck ntpd peers list"
        ntpdc -p
        fi
        echo "The date/time is now:"
        date
        echo "If this is correct, then everything is working properly"
        echo "*************************************************"
        cecho "* NTP installed" $boldgreen
        echo "*************************************************"
    fi
fi

ngxinstallstarttime=$(TZ=UTC date +%s.%N)
{    
ngxinstallmain
} 2>&1 | tee "${CENTMINLOGDIR}/centminmod_ngxinstalltime_${DT}.log"
[[ "${PIPESTATUS[*]}" = "0 0" ]] || exit 1
wait

ngxinstallendtime=$(TZ=UTC date +%s.%N)
NGXINSTALLTIME=$(echo "scale=2;$ngxinstallendtime - $ngxinstallstarttime"|bc )

echo "" >> "${CENTMINLOGDIR}/centminmod_ngxinstalltime_${DT}.log"
echo "Total Nginx First Time Install Time: $NGXINSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_ngxinstalltime_${DT}.log"
ls -lah "${CENTMINLOGDIR}/centminmod_ngxinstalltime_${DT}.log"

if [[ "$MARIADB_INSTALLTWELVETHREE" = [yY] && "$MARIADB_INSTALLTENTWO" = [nN] ]]; then
  mariadbtwelvethree_installfunct
elif [[ "$MARIADB_INSTALLELEVENEIGHT" = [yY] && "$MARIADB_INSTALLTENTWO" = [nN] ]]; then
  mariadbeleveneight_installfunct
elif [[ "$MARIADB_INSTALLELEVENFOUR" = [yY] && "$MARIADB_INSTALLTENTWO" = [nN] ]]; then
  mariadbelevenfour_installfunct
elif [[ "$MARIADB_INSTALLTENELEVEN" = [yY] && "$MARIADB_INSTALLTENTWO" = [nN] ]]; then
  if [[ "$CENTOS_TEN" -eq '10' ]]; then
    mariadbteneleven_installfunct
  else
    mariadbteneleven_installfunct
  fi
elif [[ "$MARIADB_INSTALLTENSIX" = [yY] && "$MARIADB_INSTALLTENTWO" = [nN] ]]; then
  mariadbtensix_installfunct
elif [[ "$MARIADB_INSTALLTENFIVE" = [yY] && "$MARIADB_INSTALLTENTWO" = [nN] ]]; then
  mariadbtenfive_installfunct
elif [[ "$MARIADB_INSTALLTENFOUR" = [yY] && "$MARIADB_INSTALLTENTWO" = [nN] ]]; then
  mariadbtenfour_installfunct
elif [[ "$MARIADB_INSTALLTENTHREE" = [yY] && "$MARIADB_INSTALLTENTWO" = [nN] ]]; then
  if [[ "$CENTOS_EIGHT" -eq '8' ]]; then
    install_native_mariadb_ten_three install-fresh
  else
    mariadbtenthree_installfunct
  fi
elif [[ "$MARIADB_INSTALLTENTWO" = [yY] ]]; then
  mariadbtentwo_installfunct
else
  mariadbinstallfunct
fi

mysqlinstallfunct

securemysql

if [[ "$PHP_INSTALL" = [yY] ]]; then
    phpinstallstarttime=$(TZ=UTC date +%s.%N)
    echo "*************************************************"
    cecho "* Installing PHP" $boldgreen
    echo "*************************************************"

funct_centos6check

    export PHP_AUTOCONF=/usr/bin/autoconf
    export PHP_AUTOHEADER=/usr/bin/autoheader

if [ "$(rpm -qa | grep '^php*' | grep -v 'phonon-backend-gstreamer')" ]; then
  # IMPORTANT Erase any PHP installations first, otherwise conflicts may arise
  echo "${YUMDNFBIN} -y erase php*"
  ${YUMDNFBIN}${CACHESKIP} -y erase php*

fi

    if ! phpsrc_phasegate "$PHP_VERSION"; then
      echo
      cecho "=================================================================" $boldyellow
      cecho " PHP source tree missing - cannot continue into the compile phase" $boldyellow
      cecho " Nginx and MariaDB are already installed, so DO NOT re-run" $boldyellow
      cecho " ./centmin.sh install - it will be refused." $boldyellow
      cecho " Instead run: ./centmin.sh  and use menu option 5 to install PHP." $boldyellow
      cecho "=================================================================" $boldyellow
      echo
      exit 1
    fi
    cd "${DIR_TMP}/php-${PHP_VERSION}" || exit 1
    PHPVER_ID=$(awk '/PHP_VERSION_ID/ {print $3}' ${DIR_TMP}/php-${PHP_VERSION}/main/php_version.h)
    echo "PHP VERSION ID: $PHPVER_ID"

    # if ZOPCACHEDFT override enabled = yY and PHP_VERSION is not 5.5, 5.6 or 5.7
    # install Zend OpCache PECL extesnion otherwise if PHP_VERSION = 5.5
    # then php_configure.inc routine will pick up PHP_VERSION 5.5 and install
    # native Zend OpCache when ZOPCACHEDFT=yY
    PHPMVER=$(echo "$PHP_VERSION" | cut -d . -f1,2)
    echo "Initial Install PHPMVER: $PHPMVER"

    if [[ "$INITIALINSTALL" = [yY] ]]; then
      php_patches || exit $?
    fi

    if [[ "$CENTOS_SIX" -eq '6' ]]; then
        # PHP 7.3.0 + centos 6 issue https://community.centminmod.com/posts/69561/
        if [ ! -f /usr/bin/autoconf268 ]; then
            echo "yum -q -y install autoconf268"
            yum -q -y install autoconf268
        fi
        if [ -f /usr/bin/autoconf268 ]; then
            export PHP_AUTOCONF=/usr/bin/autoconf268
            export PHP_AUTOHEADER=/usr/bin/autoheader268
        fi
    fi

    ./buildconf --force
    mkdir fpm-build && cd fpm-build

  if [[ ! -f "/usr/${LIBDIR}/libmysqlclient.so" ]] && [[ -f "/usr/${LIBDIR}/libmysqlclient.so.20" ]]; then
    mkdir -p "/usr/${LIBDIR}/mysql"
    rm -rf "/usr/${LIBDIR}/mysql/libmysqlclient.so"
    ln -s "/usr/${LIBDIR}/libmysqlclient.so.20" "/usr/${LIBDIR}/mysql/libmysqlclient.so"
    ls -lah "/usr/${LIBDIR}/mysql/libmysqlclient.so"
  elif [[ ! -f "/usr/${LIBDIR}/libmysqlclient.so" ]] && [[ -f "/usr/${LIBDIR}/libmysqlclient.so.18" ]]; then
    mkdir -p "/usr/${LIBDIR}/mysql"
    rm -rf "/usr/${LIBDIR}/mysql/libmysqlclient.so"
    ln -s "/usr/${LIBDIR}/libmysqlclient.so.18" "/usr/${LIBDIR}/mysql/libmysqlclient.so"
    ls -lah "/usr/${LIBDIR}/mysql/libmysqlclient.so"
  elif [[ ! -f "/usr/${LIBDIR}/libmysqlclient.so" ]] && [[ -f "/usr/${LIBDIR}/libmysqlclient.so.16" ]]; then
    mkdir -p "/usr/${LIBDIR}/mysql"
    rm -rf "/usr/${LIBDIR}/mysql/libmysqlclient.so"
    ln -s "/usr/${LIBDIR}/libmysqlclient.so.16" "/usr/${LIBDIR}/mysql/libmysqlclient.so"
    ls -lah "/usr/${LIBDIR}/mysql/libmysqlclient.so"
  fi

funct_phpconfigure || exit $?

    cd ../

#######################################################
# check to see if centmin custom php.ini already in place

CUSTOMPHPINICHECK=$(grep 'realpath_cache_size = 1024k' /usr/local/lib/php.ini 2>/dev/null)

if [[ -z "$CUSTOMPHPINICHECK" ]]; then

    cp -f php.ini-production /usr/local/lib/php.ini
    chmod 644 /usr/local/lib/php.ini

# phpsededit

fi # check to see if centmin custom php.ini already in place


echo

#read -ep "Does this server have less than <=2048MB of memory installed ? [y/n]: " lessphpmem

#echo
#echo

if [[ "$lessphpmem" = [yY] ]]; then
    echo "$lessphpmem"
    echo -e "\nCopying php-fpm-min.conf /usr/local/etc/php-fpm.conf\n"
    cp "$CUR_DIR/config/php-fpm/php-fpm-min.conf" /usr/local/etc/php-fpm.conf
    phptuning
else
    echo "$lessphpmem"
    echo -e "\nCopying php-fpm.conf /usr/local/etc/php-fpm.conf\n"
    cp "$CUR_DIR/config/php-fpm/php-fpm.conf" /usr/local/etc/php-fpm.conf
    phptuning
fi
phpfpm_children_auto

if [[ "$CENTOS_TEN" -eq '10' ]]; then
  sed -i 's|\/var\/run\/php-fpm\/php-fpm.pid|\/run\/php-fpm\/php-fpm.pid|' /usr/local/etc/php-fpm.conf
elif [[ "$CENTOS_NINE" -eq '9' ]]; then
  sed -i 's|\/var\/run\/php-fpm\/php-fpm.pid|\/run\/php-fpm\/php-fpm.pid|' /usr/local/etc/php-fpm.conf
fi


    cp "$CUR_DIR/init/php-fpm" /etc/init.d/php-fpm

# add check for Windows CLRF line endings
if [ ! -f /usr/bin/file ]; then
    time $YUMDNFBIN -q -y install file${DISABLEREPO_DNF}
fi
if [[ "$(file /etc/init.d/php-fpm)" =~ CRLF && -f /etc/init.d/php-fpm ]]; then
    if [ ! -f /usr/bin/dos2unix ]; then
        time $YUMDNFBIN -q -y install dos2unix${DISABLEREPO_DNF}
    fi
    echo "detected CRLF line endings converting to Unix LF"
    dos2unix /etc/init.d/php-fpm
fi

    chmod +x /etc/init.d/php-fpm

    mkdir -p /var/run/php-fpm
    chmod 755 /var/run/php-fpm
    touch $PHP_PID_PATH
    chown nginx:nginx /var/run/php-fpm
    chown root:root $PHP_PID_PATH

    mkdir /var/log/php-fpm/
    touch /var/log/php-fpm/www-error.log
    touch /var/log/php-fpm/www-php.error.log
    touch /var/log/php-fpm/www-slow.log
    chmod 0666 /var/log/php-fpm/www-error.log
    chmod 0666 /var/log/php-fpm/www-php.error.log
    chmod 0666 /var/log/php-fpm/www-slow.log
    fpmconfdir

    #chown -R root:nginx /var/lib/php/session/
    chkconfig --levels 235 php-fpm on
    #systemctl restart php-fpm 2>/dev/null
    # /etc/init.d/php-fpm force-quit
    /usr/local/sbin/php-fpm -t || exit $?
    if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$SWITCH_PHPFPM_SYSTEMD" = [yY] && -f "$CUR_DIR/tools/php-systemd.sh" && -d /run/systemd/system ]]; then
      # php-systemd.sh replaces the init.d script with php-fpm.service and starts it;
      # EL10 hosts without the chkconfig package have no /etc/init.d to start from.
      # /run/systemd/system: systemd is running, otherwise start the init.d script
      $CUR_DIR/tools/php-systemd.sh fpm-systemd
      systemctl is-active --quiet php-fpm || exit 1
    else
      service php-fpm start || exit $?
    fi
    fileinfo_standalone || exit $?

if [[ "$(grep exclude /etc/yum.conf)" && "$MDB_INSTALL" = y ]]; then
    cecho "exclude line exists... adding nginx* mysql* php* exclusions" $boldgreen
    yum_exclude_add 'nginx*' 'mysql*' 'php*'
elif [[ "$(grep exclude /etc/yum.conf)" ]]; then
    cecho "exclude line exists... adding nginx* php* exclusions" $boldgreen
    yum_exclude_add 'nginx*' 'php*'
fi


if [[ ! "$(grep exclude /etc/yum.conf)" && "$MDB_INSTALL" = y ]]; then

cecho "Can't find exclude line in /etc/yum.conf.. adding exclude line for nginx* mysql* php*" $boldgreen

echo "exclude=nginx* mysql* php*">> /etc/yum.conf

elif [[ ! "$(grep exclude /etc/yum.conf)" ]]; then

cecho "Can't find exclude line in /etc/yum.conf... adding exclude line for nginx* php*" $boldgreen

echo "exclude=nginx* php*">> /etc/yum.conf

fi

max_spawn_rate_check
funct_logphprotate
run_after_php_install || exit $?

        echo
        echo "lscpu"
        lscpu
        echo
        echo "CFLAGS=$CFLAGS"
        echo "CXXFLAGS=$CXXFLAGS"
        echo "GCC_NONNATIVEFLAGS=$GCC_NONNATIVEFLAGS"
        echo

    echo "*************************************************"
    cecho "* PHP installed" $boldgreen
    echo "*************************************************"
    phpinstallendtime=$(TZ=UTC date +%s.%N)
    PHPINSTALLTIME=$(echo "scale=2;$phpinstallendtime - $phpinstallstarttime"|bc )

    echo "" >> "${CENTMINLOGDIR}/centminmod_phpinstalltime_${DT}.log"
    echo "Total PHP First Time Install Time: $PHPINSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_phpinstalltime_${DT}.log"
    ls -lah "${CENTMINLOGDIR}/centminmod_phpinstalltime_${DT}.log" 
fi

xcacheinstall_ask

#if [ "$xcacheinstallcheck" != 'y' ]; then
    #cecho "* If you installed Xcache, DO NOT install APC" $boldgreen
#fi # xcacheinstallcheck

#ASK "Install APC? (By default uses 32MB RAM) [y/n] "
# if ZOPCACHEDFT override enabled = yY then skip APC Cache install
if [[ "$APCINSTALL" = [yY] && "$ZOPCACHEDFT" = [nN] ]]; then
  funct_apcsourceinstall
fi

# ZOPCACHE_OVERRIDE=y allows you to override PHP 5.5-7.0's inbuilt included
# Zend Opcache version with one available from pecl site
if [[ "$ZOPCACHEDFT" = [yY] ]] && [[ "$PHPMVER" = 5.[234] || "$ZOPCACHE_OVERRIDE" = [yY] ]]; then
  zopcacheinstall
fi

# if PHP_VERSION = 5.5 or newer will need to setup a zendopcache.ini settings file
if [[ "$PHPMVER" > 5.4 && "$ZOPCACHE_OVERRIDE" != [yY] ]] && [[ "$APCINSTALL" = [nN] || "$ZOPCACHEDFT" = [yY] ]]; then
  zopcache_initialini
fi

phpsededit
# PHP_OPCACHE_JIT / EL9/EL10 PHP_HUGEPAGES, now that zendopcache.ini has its final memory size
opcache_tuning_ini

# igbinary still needed for libmemcached PHP extension if ZOPCACHE=yY
# or for redis php extension
if [[ "$APCINSTALL" = [nN] || "$ZOPCACHEDFT" = [yY] ]]; then
  funct_igbinaryinstall || exit $?
fi

postfix_presetup

echo "incmemcachedinstall"
incmemcachedinstall || return $?

echo "csfinstalls"
csfinstalls

echo "csfcron_setup"
csfcron_setup

echo "siegeinstall"
siegeinstall

echo "installpythonfuct"
installpythonfuct

echo "mailparseinstall"
mailparseinstall || return $?

# PHP 8.4+: imap from PECL when PHPIMAP=y (PHP 8.3 and older build it in). A thread-safe
# PHP gets none by design (phpimap_pecl_install says why), which is not a failed install
echo "phpimap_pecl_install"
if phpimap_zts; then
  phpimap_pecl_install || return $?
else
  php_ext_optional imap "$PHPIMAP" phpimap_pecl_install || return $?
fi

echo "imagickinstall"
imagickinstall || return $?

echo "geoipphpext"
geoipphpext || return $?

echo "geoiptwolite_phpext_install"
geoiptwolite_phpext_install || return $?

if [[ "$PHPREDIS" = [yY] ]]; then
    echo "redisinstall"
    php_ext_optional redis "$PHPREDIS" redisinstall || return $?
fi

if [[ "$REDIS_SERVER_INSTALL" = [yY] ]]; then
  echo "redis_server_install"
  redis_server_install
fi

echo "mongodbinstall"
php_ext_optional mongodb "$PHPMONGODB" mongodbinstall || return $?

echo "swooleinstall"
php_ext_optional swoole "$PHPSWOOLE" swooleinstall || return $?

echo "zopfliinstall"
php_ext_optional zopfli "$PHPZOPFLI" zopfliinstall || return $?

if [[ "$PHPMSSQL" = [yY] ]]; then
  echo "php_mssqlinstall"
  php_mssqlinstall
fi

if [[ "$PHP_BROTLI" = [yY] ]]; then
  echo "php_ext_brotli"
  php_ext_optional brotli "$PHP_BROTLI" php_ext_brotli || return $?
fi

if [[ "$PHP_LZFOUR" = [yY] ]]; then
  echo "php_ext_lzfour"
  php_ext_optional lz4 "$PHP_LZFOUR" php_ext_lzfour || return $?
fi

if [[ "$PHP_LZF" = [yY] ]]; then
  echo "php_ext_lzf"
  php_ext_optional lzf "$PHP_LZF" php_ext_lzf || return $?
fi

if [[ "$PHP_ZSTD" = [yY] ]]; then
  echo "php_ext_zstd"
  php_ext_optional zstd "$PHP_ZSTD" php_ext_zstd || return $?
fi

if [[ "$PHPTIMEZONEDB" = [yY] ]]; then
  echo "phptimezonedb_install"
  php_timezonedb_optional
fi

if [[ "$PHP_MCRYPTPECL" = [yY] ]] && [[ "$PHPMVER" = '7.4' ]]; then
  if [ -f /usr/local/src/centminmod/addons/php74-mcrypt.sh ]; then
    /usr/local/src/centminmod/addons/php74-mcrypt.sh menu
  fi
elif [[ "$PHP_MCRYPTPECL" = [yY] ]] && [[ "$PHPMVER" = '7.3' ]]; then
  if [ -f /usr/local/src/centminmod/addons/php73-mcrypt.sh ]; then
    /usr/local/src/centminmod/addons/php73-mcrypt.sh menu
  fi
elif [[ "$PHP_MCRYPTPECL" = [yY] ]] && [[ "$PHPMVER" = '7.2' ]]; then
  if [ -f /usr/local/src/centminmod/addons/php72-mcrypt.sh ]; then
    /usr/local/src/centminmod/addons/php72-mcrypt.sh menu
  fi
fi

if [[ "$NSD_INSTALL" = [yY] ]]; then
    echo "nsdinstall"
    nsdinstall
fi

php-config --version | cut -d . -f1,2 | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
PHPSEVEN_CHECKVER=$?
echo "$PHPSEVEN_CHECKVER"
if [[ "$PHPSEVEN_CHECKVER" = '0' ]]; then
  if [[ "$PHPMVER" = '7.3' && -f "${CONFIGSCANDIR}/memcache.ini" ]]; then
      # cecho "PHP 7.3 detected removing incompatible ${CONFIGSCANDIR}/memcache.ini" $boldyellow
      # cecho "rm -rf ${CONFIGSCANDIR}/memcache.ini" $boldyellow
      # systemctl restart php-fpm >/dev/null 2>&1
      echo
  fi
fi

echo "pureftpinstall"
pureftpinstall

if [ -f "$CUR_DIR/Extras/nginx-update.sh" ];
then
    chmod +x "$CUR_DIR/Extras/nginx-update.sh"
fi

echo "source_pcreinstall"
source_pcreinstall || exit $?

echo
shortcutsinstall

echo
python_alternatives_setup
if [[ -f /usr/bin/python3 && -f /usr/bin/pip ]]; then
  echo
  echo "python3 --version"
  python3 --version
  echo "pip --version"
  pip --version
fi

if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ -f "$CUR_DIR/tools/journald-set.sh config" ]]; then
  echo
  "$CUR_DIR/tools/journald-set.sh" config
fi

echo
cecho "**********************************************************************" $boldgreen
cecho "* Starting Services..." $boldgreen
cecho "**********************************************************************" $boldgreen
if [[ "$NSD_INSTALL" = [yY] && -f /etc/init.d/nsd ]]; then
  /etc/init.d/nsd start
fi

if [ -f /etc/init.d/ntpd ]; then
  /etc/init.d/ntpd start
fi

if [[ "$CENTOS_TEN" = '10' ]] && [[ "$MDB_INSTALL" = [yY] || "$MDB_YUMREPOINSTALL" = [yY] ]]; then
  sleep 2
  # Only reload systemd if not in container
  if ! is_container; then
    systemctl daemon-reload -q
  fi
  service php-fpm stop >/dev/null 2>&1
  sleep 2
  systemctl restart mariadb -q
  service php-fpm start >/dev/null 2>&1
  if ! is_mariadb_active -q; then
    sleep 8
    if ! is_container; then
      systemctl daemon-reload -q
    fi
    systemctl restart mariadb -q
    if is_mariadb_active -q; then
      echo "Starting mariadb (via systemctl): [ OK ]"
    else
      echo "Starting mariadb (via systemctl): [ Failed ]"
      echo "MariaDB log saved at: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mariadb-server-failed-startup.log"
      if is_container; then
        # For containers, save MariaDB error log instead of journalctl
        if [ -f /var/lib/mysql/*.err ]; then
          cat /var/lib/mysql/*.err | sed -e "s|$(hostname)|hostname|g" > "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mariadb-server-failed-startup.log"
        else
          echo "Container environment: No MariaDB error log found" > "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mariadb-server-failed-startup.log"
        fi
      else
        journalctl -u mariadb --no-pager | sed -e "s|$(hostname)|hostname|g" > "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mariadb-server-failed-startup.log"
      fi
    fi
  fi
elif [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' ]] && [[ "$MDB_INSTALL" = [yY] || "$MDB_YUMREPOINSTALL" = [yY] ]]; then
  sleep 2
  systemctl daemon-reload -q
  service php-fpm stop >/dev/null 2>&1
  sleep 2
  systemctl restart mariadb -q
  service php-fpm start >/dev/null 2>&1
  if [[ "$(systemctl is-active mariadb -q; echo $?)" -ne '0' ]]; then
    sleep 8
    systemctl daemon-reload -q
    systemctl restart mariadb -q
    if [[ "$(systemctl is-active mariadb -q; echo $?)" -eq '0' ]]; then
      echo "Starting mariadb (via systemctl): [ OK ]"
    else
      echo "Starting mariadb (via systemctl): [ Failed ]"
      echo "MariaDB log saved at: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mariadb-server-failed-startup.log"
      journalctl -u mariadb --no-pager | sed -e "s|$(hostname)|hostname|g" > "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mariadb-server-failed-startup.log"
    fi
  fi
elif [[ "$MDB_INSTALL" = [yY] || "$MDB_YUMREPOINSTALL" = [yY] ]] && [ -f /etc/init.d/mysql ]; then
  sleep 3
  /etc/init.d/mysql restart
fi

if [[ "$NGINX_INSTALL" = [yY] && -f /usr/lib/systemd/system/nginx.service ]]; then
  sleep 2
  /usr/local/sbin/nginx -t || exit $?
  systemctl daemon-reload -q || exit $?
  systemctl start nginx || exit $?
elif [[ "$NGINX_INSTALL" = [yY] && -f /etc/init.d/nginx ]]; then
  sleep 2
  /usr/local/sbin/nginx -t || exit $?
  service nginx start || exit $?
fi

if [[ "$MYSQL_INSTALL" = [yY] && -f /etc/init.d/mysqld ]]; then
  /etc/init.d/mysqld start
fi

if [[ "$(service postfix status >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
  sleep 2
  service postfix restart
fi

# if [[ "$PUREFTPD_DISABLED" != [yY] && "$(service pure-ftpd status >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
#   sleep 2
#   service pure-ftpd restart
# fi

if [[ "$(service csf status >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
  sleep 2
  service csf start
fi

if [[ "$(service lfd status >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
  sleep 2
  service lfd start
fi

echo

cd

funct_openvz_stacksize
checkxcacheadmin


#     echo "*************************************************"
#     cecho "* Running updatedb command. Please wait...." $boldgreen
#     echo "*************************************************"

# time updatedb

centminfinish || exit $?
memcacheadmin
phpiadmin

    if [ -f "${CENTMINLOGDIR}/zendopcache_passfile.txt" ]; then
      echo "*************************************************"
      cecho "* Zend Opcache Stats Password / URL" $boldgreen
      echo "*************************************************"
      cat "${CENTMINLOGDIR}/zendopcache_passfile.txt"
    fi

    echo "*************************************************"
    cecho "* MariaDB Security Setup" $boldgreen
    echo "*************************************************"

if [[ "$MDB_INSTALL" == [yY] || "$MYSQL_INSTALL" == [yY] || "$UNATTENDED" == [yY] ]]; then
  # securemysql
  show_mysqlpass
else
  # securemysql
  show_mysqlpass
fi

    echo "*************************************************"
    cecho "* MariaDB Security Setup Completed" $boldgreen
    echo "*************************************************"

disk_cleanups
bookmark
php_ext_optional_report

sync 

if [[ ! -f /.dockerenv && ! -f /proc/user_beancounters && "$(virt-what | grep -o lxc)" != 'lxc' ]]; then
  echo 3 > /proc/sys/vm/drop_caches || true
fi

}


#####################################################################
#####################################################################
# functions

funct_centos6check() {


if [[ "$CENTOSVER" > 5.5 ]]; then

MCRYPT=" --with-mcrypt"

else

MCRYPT=""

fi

}


# funct_phpupgrade was here
# funct_memcachedreinstall was here

funct_timestamp() {


echo "..."
echo "Time:"   
echo "********************************"
echo "================================"
date
echo "================================"
echo "********************************"

}

funct_installiopingcentmin() {
    if [ ! -f /usr/bin/ioping ]; then
        echo ""
        cecho "--------------------------------------------------------" $boldyellow
        echo "ioping installing..."
        cecho "--------------------------------------------------------" $boldyellow
        time $YUMDNFBIN -q -y install ioping${DISABLEREPO_DNF}
        echo ""
        cecho "--------------------------------------------------------" $boldyellow
        echo "ioping installed"
        /usr/bin/ioping -v
        cecho "--------------------------------------------------------" $boldyellow
        echo ""
    else
        echo "ioping already installed"
        echo
        exit
    fi
}

funct_selinux() {
    if [ -f /etc/selinux/config ]; then
        SELINUXCONFIGFILE='/etc/selinux/config'
        SELINUXCHECK=$(grep '^SELINUX=' /etc/selinux/config | cut -d '=' -f2)
        
        if [[ "$SELINUXCHECK" == 'enforcing' ]]; then
         echo ""
            cecho "---------------------------------------------" $boldyellow
         echo "Checking SELinux status...."
         echo "SELinux enabled"
         echo ""
         read -ep "Do you want to disable SELinux ? [y/n]: " disableselinux
            cecho "---------------------------------------------" $boldyellow
         echo ""
        
         if [[ "$disableselinux" == [yY] ]]; then
        
         echo ""
            cecho "---------------------------------------------" $boldyellow
         echo "Disabling SELinux..."
        
         sed -i 's/SELINUX=enforcing/SELINUX=disabled/g' $SELINUXCONFIGFILE
            sed -i 's/SELINUX=permissive/SELINUX=disabled/g' $SELINUXCONFIGFILE
         setenforce 0
        
         echo ""
            cecho "---------------------------------------------" $boldyellow
         echo "checking $SELINUXCONFIGFILE"
        
         cat "$SELINUXCONFIGFILE" | grep '^SELINUX='
        
            cecho "---------------------------------------------" $boldyellow
         echo ""
        
         exit
        
         else
                exit
         fi
        else
         echo ""
            cecho "---------------------------------------------" $boldyellow
         echo "checking $SELINUXCONFIGFILE"
         echo "SELinux already disabled"
         echo "SELINUX=$SELINUXCHECK"
            cecho "---------------------------------------------" $boldyellow
         echo ""
         exit      
        fi
    else
        echo ""
         cecho "---------------------------------------------" $boldyellow
        echo "SELinux already disabled"
         cecho "---------------------------------------------" $boldyellow
        echo ""
        exit      
    fi
}

funct_showtempfile() {

    echo "*************************************************"
  cat "$TMP_MSGFILE"
    echo "*************************************************"

}

funct_mktempfile() {

if [[ ! -d "$DIR_TMP"/msglogs ]]; then
cd "$DIR_TMP"
mkdir msglogs
chmod 1777 "$DIR_TMP/msglogs"
fi

TMP_MSGFILE="$DIR_TMP/msglogs/$RANDOM.msg"

}

function cleanup_msg {
  rm -f "$TMP_MSGFILE"
  exit 1
}

# http://linuxcommand.org/wss0160.php
trap cleanup_msg SIGHUP SIGINT SIGTERM SIGTSTP

# end functions
#####################################################################
#####################################################################

# main menu
# inc/mainmenu.inc
# inc/mainmenu_cli.inc
#########################################################

if [[ "$1" = 'install' ]]; then
    starttime=$(TZ=UTC date +%s.%N)
    INITIALINSTALL='y'
    export INITIALINSTALL='y'

    # skip cache update check for first time install YUM runs
    if [[ "$INITIALINSTALL" = [yY] ]]; then
        # CACHESKIP=' -C'
        CACHESKIP=""
    else
        CACHESKIP=""
    fi

    if [[ "$INITIALINSTALL" = [Yy] ]]; then
        lowmemcheck initialinstall || exit $?
    else
        lowmemcheck || exit $?
    fi
    # setramdisk
    centminlog
    diskalert
    {
    
    CHECKCENTMINMODINSTALL=$(ls /etc/init.d | grep -E '(csf|lfd|nginx|php-fpm|^nsd)')
    if [ ! -z "$CHECKCENTMINMODINSTALL" ]; then
    echo ""
    echo "Centmin Mod previous installation detected. "
    echo ""
    echo "If you are upgrading a server which already previously had Centmin Mod installed"
    echo "you DO NOT need to run option #1, instead run option #4 & then #5 for upgrading"
    echo "Nginx web server and upgrading PHP."
    echo ""
    echo "exiting script"
    exit
    fi
    
    cmm_php_fatal_clear
    if [[ "$PHP_INSTALL" = [yY] ]]; then php_trainer_lock_build install || exit $?; fi
    dlstarttime=$(TZ=UTC date +%s.%N)
    {    
    alldownloads || exit $?
    } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_downloadtimes_${DT}.log"
    [[ "${PIPESTATUS[*]}" = "0 0" ]] || exit 1
    wait
    if cmm_php_fatal_pending; then
      echo
      cecho "=================================================================" $boldyellow
      cecho " PHP ${PHP_VERSION} source download/validation FAILED" $boldyellow
      cecho "=================================================================" $boldyellow
      cat "${CENTMINLOGDIR}/.cmm_install_fatal_${DT}_$$"
      echo
      cecho " PHP compilation/installation has NOT started." $boldyellow
      cecho " Fix connectivity or the PHP mirror, then simply re-run:" $boldyellow
      cecho "   ./centmin.sh install" $boldyellow
      echo
      cecho " Download log: ${CENTMINLOGDIR}/centminmod_downloadtimes_${DT}.log" $boldyellow
      cecho " Install log:  ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log" $boldyellow
      cecho "=================================================================" $boldyellow
      echo
      rm -f "${DIR_TMP}/php-${PHP_VERSION}.tar."*
      exit 1
    fi

    dlendtime=$(TZ=UTC date +%s.%N)
    DOWNLOADTIME=$(echo "scale=2;$dlendtime - $dlstarttime"|bc )

    echo "" >> "${CENTMINLOGDIR}/centminmod_downloadtimes_${DT}.log"
    echo "Total YUM + Source Download Time: $DOWNLOADTIME seconds" >> "${CENTMINLOGDIR}/centminmod_downloadtimes_${DT}.log"
    ls -lah "${CENTMINLOGDIR}/centminmod_downloadtimes_${DT}.log"

    funct_centmininstall || exit $?
    php_trainer_unlock_build

    # setup command shortcut aliases 
    # given the known download location
    # updated method for cmdir and centmin shorcuts
    sed -i '/cmdir=/d' /root/.bashrc
    sed -i '/centmin=/d' /root/.bashrc
    rm -rf /usr/bin/cmdir
    alias cmdir="pushd ${SCRIPT_DIR}"
    echo "alias cmdir='pushd ${SCRIPT_DIR}'" >> /root/.bashrc
cat > "/usr/bin/centmin" << EOF
#!/bin/bash
pushd "$SCRIPT_DIR"; . ./centmin.sh
cleanup_msg() {
  exit 1
}

trap cleanup_msg SIGHUP SIGINT SIGTERM SIGTSTP
EOF
    if [[ "$(id -u)" -ne '0' ]]; then
      sed -i '/cmdir=/d' $HOME/.bashrc
      sed -i '/centmin=/d' $HOME/.bashrc
      rm -rf /usr/bin/cmdir
      alias cmdir="pushd ${SCRIPT_DIR}"
      echo "alias cmdir='pushd ${SCRIPT_DIR}'" >> $HOME/.bashrc
    fi
    chmod 0700 /usr/bin/centmin

    unsetramdisk

    echo "$SCRIPT_VERSION" > /etc/centminmod-release
    #echo "$SCRIPT_VERSION #`date`" >> /etc/centminmod-versionlog
    } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log"
if [[ "${PIPESTATUS[*]}" != "0 0" ]]; then
  echo "Centmin Mod install aborted - see ${CENTMINLOGDIR}/"
  exit 1
fi
    
if cmm_php_fatal_pending; then
  cmm_php_fatal_clear
  echo "Centmin Mod install aborted - see ${CENTMINLOGDIR}/"
  exit 1
fi
    
    if [ "$CCACHEINSTALL" == 'y' ]; then
    
        # check if ccache installed first
        if [ -f /usr/bin/ccache ]; then
    { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log"
        fi
    fi
    
    endtime=$(TZ=UTC date +%s.%N)
    INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
    echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log"
    echo "Total Centmin Mod Install Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log"
    
    exit 0
else
        if [[ "$ENABLE_MENU" = [yY] ]]; then
            while :
            do
            # clear
                # display menu
            cecho "--------------------------------------------------------" $boldyellow
            cecho "     Centmin Mod Menu $branchname centminmod.com     " $boldgreen
            cecho "--------------------------------------------------------" $boldyellow
            cecho "1).  Centmin Install" $boldgreen
            cecho "2).  Add Nginx vhost domain" $boldgreen
            cecho "3).  NSD setup domain name DNS" $boldgreen
            cecho "4).  Nginx Upgrade / Downgrade" $boldgreen
            cecho "5).  PHP Upgrade / Downgrade" $boldgreen
            cecho "6).  MySQL User Database Management" $boldgreen
            cecho "7).  Persistent Config File Management" $boldgreen
            cecho "8).  PostgreSQL Server Management" $boldgreen
            cecho "9).  Option Being Revised (TBA)" $boldgreen
            cecho "10). Memcached Server Re-install" $boldgreen
            cecho "11). MariaDB MySQL Upgrade & Management" $boldgreen
            cecho "12). Zend OpCache Install/Re-install" $boldgreen
            cecho "13). Install/Reinstall Redis PHP Extension" $boldgreen
            cecho "14). SELinux disable" $boldgreen
            cecho "15). Install/Reinstall ImagicK PHP Extension" $boldgreen
            cecho "16). Change SSHD Port Number" $boldgreen
            cecho "17). Multi-thread compression: zstd,pigz,pbzip2,lbzip2" $boldgreen
            cecho "18). Suhosin PHP Extension install" $boldgreen
            cecho "19). Install FFMPEG and FFMPEG PHP Extension" $boldgreen
            cecho "20). NSD Install/Re-Install" $boldgreen
            cecho "21). Data Transfer" $boldgreen
            cecho "22). Add Wordpress Nginx vhost + Cache Plugin" $boldgreen
            cecho "23). Update Centmin Mod Code Base" $boldgreen
            cecho "24). Exit" $boldgreen
            cecho "--------------------------------------------------------" $boldyellow
        
            read -ep "Enter option [ 1 - 24 ] " option
            # without this the menu repeats for ever once standard input has ended
            if [[ "$?" -ne '0' && -z "$option" ]]; then
                echo
                echo "Error: no more input, leaving the menu"
                exit 1
            fi
            cecho "--------------------------------------------------------" $boldyellow
        
        #########################################################
        
        case "$option" in
        1)
            CM_MENUOPT=1
            starttime=$(TZ=UTC date +%s.%N)
            echo
            echo "Submenu Option 1 Deprecated"
            echo "Official install method at https://centminmod.com/install.html"
            echo
            endtime=$(TZ=UTC date +%s.%N)
            INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
            echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install_submenu1.log"
            echo "centmin.sh submenu option 1: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install_submenu1.log"
            
            exit 0
        
        ;;
        install)
            CM_MENUOPT=install
            starttime=$(TZ=UTC date +%s.%N)
            INITIALINSTALL='y'
            export INITIALINSTALL='y'

            # skip cache update check for first time install YUM runs
            if [[ "$INITIALINSTALL" = [yY] ]]; then
                # CACHESKIP=' -C'
                CACHESKIP=""
            else
                CACHESKIP=""
            fi

            if [[ "$INITIALINSTALL" = [Yy] ]]; then
                lowmemcheck initialinstall || exit $?
            else
                lowmemcheck || exit $?
            fi
            # setramdisk
            centminlog
            diskalert
            {
            
            CHECKCENTMINMODINSTALL=$(ls /etc/init.d | grep -E '(csf|lfd|nginx|php-fpm|^nsd)')
            if [ ! -z "$CHECKCENTMINMODINSTALL" ]; then
            echo ""
            echo "Centmin Mod previous installation detected. "
            echo ""
            echo "If you are upgrading a server which already previously had Centmin Mod installed"
            echo "you DO NOT need to run option #1, instead run option #4 & then #5 for upgrading"
            echo "Nginx web server and upgrading PHP."
            echo ""
            echo "exiting script"
            exit
            fi
            
            cmm_php_fatal_clear
            if [[ "$PHP_INSTALL" = [yY] ]]; then php_trainer_lock_build install || exit $?; fi
            alldownloads || exit $?
            if cmm_php_fatal_pending; then
              echo
              cecho "=================================================================" $boldyellow
              cecho " PHP ${PHP_VERSION} source download/validation FAILED" $boldyellow
              cecho "=================================================================" $boldyellow
              cat "${CENTMINLOGDIR}/.cmm_install_fatal_${DT}_$$"
              echo
              cecho " PHP compilation/installation has NOT started." $boldyellow
              cecho " Fix connectivity or the PHP mirror, then simply re-run:" $boldyellow
              cecho "   ./centmin.sh install" $boldyellow
              echo
              cecho " Install log:  ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log" $boldyellow
              cecho "=================================================================" $boldyellow
              echo
              rm -f "${DIR_TMP}/php-${PHP_VERSION}.tar."*
              exit 1
            fi
            funct_centmininstall || exit $?
            php_trainer_unlock_build

    # setup command shortcut aliases 
    # given the known download location
    # updated method for cmdir and centmin shorcuts
    sed -i '/cmdir=/d' /root/.bashrc
    sed -i '/centmin=/d' /root/.bashrc
    rm -rf /usr/bin/cmdir
    alias cmdir="pushd ${SCRIPT_DIR}"
    alias fpm-errlog='tail -10 /var/log/php-fpm/www-error.log'
    alias fpm-phperrlog='tail -10 /var/log/php-fpm/www-php.error.log'
    alias fpm-slowlog='tail -10 /var/log/php-fpm/www-slow.log'
    echo "alias fpm-errlog='tail -10 /var/log/php-fpm/www-error.log'" >> /root/.bashrc
    echo "alias fpm-phperrlog='tail -10 /var/log/php-fpm/www-php.error.log'" >> /root/.bashrc
    echo "alias fpm-slowlog='tail -10 /var/log/php-fpm/www-slow.log'" >> /root/.bashrc
    echo "alias cmdir='pushd ${SCRIPT_DIR}'" >> /root/.bashrc
    if [[ "$(id -u)" -ne '0' ]]; then
      sed -i '/cmdir=/d' $HOME/.bashrc
      sed -i '/centmin=/d' $HOME/.bashrc
      rm -rf /usr/bin/cmdir
      echo "alias fpm-errlog='tail -10 /var/log/php-fpm/www-error.log'" >> $HOME/.bashrc
      echo "alias fpm-phperrlog='tail -10 /var/log/php-fpm/www-php.error.log'" >> $HOME/.bashrc
      echo "alias fpm-slowlog='tail -10 /var/log/php-fpm/www-slow.log'" >> $HOME/.bashrc
      echo "alias cmdir='pushd ${SCRIPT_DIR}'" >> $HOME/.bashrc
    fi
cat > "/usr/bin/centmin" << EOF
#!/bin/bash
pushd "$SCRIPT_DIR"; . ./centmin.sh
cleanup_msg() {
  exit 1
}

trap cleanup_msg SIGHUP SIGINT SIGTERM SIGTSTP
EOF
    chmod 0700 /usr/bin/centmin

            unsetramdisk

            echo "$SCRIPT_VERSION" > /etc/centminmod-release
            #echo "$SCRIPT_VERSION #`date`" >> /etc/centminmod-versionlog
            } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log"
if [[ "${PIPESTATUS[*]}" != "0 0" ]]; then
  echo "Centmin Mod install aborted - see ${CENTMINLOGDIR}/"
  exit 1
fi
            
if cmm_php_fatal_pending; then
  cmm_php_fatal_clear
  echo "Centmin Mod install aborted - see ${CENTMINLOGDIR}/"
  exit 1
fi
            
            if [ "$CCACHEINSTALL" == 'y' ]; then
            
                # check if ccache installed first
                if [ -f /usr/bin/ccache ]; then
            { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log"
                fi
            fi
            
            endtime=$(TZ=UTC date +%s.%N)
            INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
            echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log"
            echo "Total Centmin Mod Install Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_install.log"
            
            exit 0
        
        ;;
        2|addvhost)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_addvhost.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_addvhost.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_nginx_addvhost.log"
        fi
        # set_logdate
        CM_MENUOPT=2
        centminlog
        {
        site_install_run funct_nginxaddvhost
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_addvhost.log"
        site_install_status "${PIPESTATUS[@]}"
        
        ;;
        3|nsdsetup)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nsd_setup.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nsd_setup.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_nsd_setup.log"
        fi
        # set_logdate
        CM_MENUOPT=3
        centminlog
        {
        funct_nsdsetup
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nsd_setup.log"
        
        ;;
        4|nginxupgrade)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_nginx_upgrade.log"
        fi
        # set_logdate
        CM_MENUOPT=4
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        diskalert
        csftweaks
        
        {
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        #yumskipinstall
        if [[ "$yuminstallrun" == [yY] ]]; then
        yuminstall
        fi
        funct_nginxupgrade
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log"
        NGINX_UPGRADE_STATUS=$(( PIPESTATUS[0] != 0 ? PIPESTATUS[0] : PIPESTATUS[1] ))
        if [[ "$NGINX_UPGRADE_STATUS" -ne 0 ]]; then
            exit "$NGINX_UPGRADE_STATUS"
        fi
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log"
        echo "Total Nginx Upgrade Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log"
        tail -1 "${CENTMINLOGDIR}/$(ls -Art ${CENTMINLOGDIR}/ | grep 'nginx_upgrade.log' | tail -1)"
        
        ;;
        5|phpupgrade)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_php_upgrade.log"
        fi
        # set_logdate
        CM_MENUOPT=5
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        diskalert
        csftweaks
        
        {
        cmm_php_fatal_clear
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        #yumskipinstall
        if [[ "$yuminstallrun" == [yY] ]]; then
        yuminstall
        fi
        funct_phpupgrade || exit $?
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
        PHP_UPGRADE_STATUS=$(( PIPESTATUS[0] != 0 ? PIPESTATUS[0] : PIPESTATUS[1] ))
        if cmm_php_fatal_pending; then
            cmm_php_fatal_clear
            echo
            cecho "PHP upgrade aborted - source download/validation failed. Existing PHP was NOT modified." $boldyellow
            cecho "See ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log for the error." $boldyellow
            exit 1
        fi
        if [[ "$PHP_UPGRADE_STATUS" -ne 0 ]]; then
            exit "$PHP_UPGRADE_STATUS"
        fi
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
        echo "Total PHP Upgrade Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
        cat "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log" | grep -E -v 'checking for|checking if|checking how|checking the|checking sys|checking whether|^checking |/fpm-build/main -I|/fpm-build/libtool |/fpm-build/include -I' > "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_minimal.log"
        tail -1 "${CENTMINLOGDIR}/$(ls -Art ${CENTMINLOGDIR}/ | grep 'php_upgrade.log' | tail -1)"
        
        ;;
        6|mysqladminshell)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mysqladminshell.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mysqladminshell.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_mysqladminshell.log"
        fi
        CM_MENUOPT=6       
        centminlog
        {
          if [ "$MYSQLADMIN_SHELL" == 'y' ]; then
            mysql_admin_menu
            exit 0
          else
            echo "TBA"
          fi
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_mysqladminshell.log"       
        ;;
        7|persistentconfig)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_persistent_config_override.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_persistent_config_override.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_persistent_config_override.log"
        fi
        # set_logdate
        CM_MENUOPT=7       
        centminlog
        {
        if [ "$PERSISTENT_CONFIG_MENU" == 'y' ]; then
          persistentconfig_submenu
        else
          echo "TBA"
        fi
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_persistent_config_override.log"       
        ;;
        8|postgresqlmenu)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_postgresql_menu.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_postgresql_menu.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_postgresql_menu.log"
        fi
        # set_logdate
        CM_MENUOPT=8
        centminlog
        {
        if [[ "$POSTGRESQL_MENU" == 'y' ]]; then
          postgresql_submenu
        else
          echo
          cecho "PostgreSQL Menu is disabled" $boldyellow
          echo "To enable, add to /etc/centminmod/custom_config.inc:"
          echo "POSTGRESQL_MENU='y'"
          echo
        fi
        } 2>&1 | tee -i "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_postgresql_menu.log"
        ;;
        9|installapc)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_apc_install.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_apc_install.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_apc_install.log"
        fi
        # set_logdate
        CM_MENUOPT=9
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        {
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        funct_installapc
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_apc_install.log"
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_apc_install.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_apc_install.log"
        echo "Total APC Cache Install Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_apc_install.log"
        
        ;;
        10|memcachedreinstall)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_memcached_reinstall.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_memcached_reinstall.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_memcached_reinstall.log"
        fi
        # set_logdate
        CM_MENUOPT=10
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        {
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        if [[ "$TIME_MEMCACHED" = [yY] ]]; then
            funct_memcachedreinstall > >(awk '{ print strftime("%Y-%m-%d %H:%M:%S"), $0; fflush(); }') 2>&1 || exit $?
        else
            funct_memcachedreinstall || exit $?
        fi
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_memcached_reinstall.log"
        [[ ${PIPESTATUS[0]} -eq 0 ]] || exit 1
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_memcached_reinstall.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_memcached_reinstall.log"
        echo "Total Memcached Re-Install Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_memcached_reinstall.log"
        
        ;;
        11|mariadbsubmenu)
        # set_logdate
        CM_MENUOPT=11
        mariadbsubmenu
        
        ;;
        12|zendoptcachesubmenu)
        # set_logdate
        CM_MENUOPT=12
        zendoptcachesubmenu
        
        ;;
        13|redisphp)
        # set_logdate
        CM_MENUOPT=13
        phpredis_submenu || exit $?
        
        ;;
        14|selinux)
        # set_logdate
        CM_MENUOPT=14
        funct_selinux
        
        ;;
        15|imagick)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php-imagick-install.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php-imagick-install.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_php-imagick-install.log"
        fi
        # set_logdate
        CM_MENUOPT=15
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        {
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        if [[ "$TIME_IMAGEMAGICK" = [yY] ]]; then
            imagickinstall submenu > >(awk '{ print strftime("%Y-%m-%d %H:%M:%S"), $0; fflush(); }') 2>&1 || exit $?
        else
            imagickinstall submenu || exit $?
        fi
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php-imagick-install.log"
        [[ ${PIPESTATUS[0]} -eq 0 ]] || exit 1
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php-imagick-install.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php-imagick-install.log"
        echo "Total ImagicK PHP Install Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php-imagick-install.log"
        
        ;;
        16|sshdport)
        # set_logdate
        CM_MENUOPT=16
        {
        funct_sshd
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_menu-option16-sshdport-change.log"

        ;;
        17|multithreadcomp)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_multithread_compression-install.log"
        fi
        # set_logdate
        CM_MENUOPT=17
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        {
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        compressmenu_notice || exit $?
        funct_pigzinstall
        # funct_pbzip2install
        # funct_lbzip2install
        funct_lzipinstall
        funct_plzipinstall
        zstdinstall
        lzfourinstall
        #funct_p7zipinstall
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log"
        [[ ${PIPESTATUS[0]} -eq 0 ]] || exit 1
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log"
        echo "Total Multi-Threaded Compression Tools Install Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log"
        
        ;;
        18|suhosininstall)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_suhosin_install.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_suhosin_install.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_suhosin_install.log"
        fi
        # set_logdate
        CM_MENUOPT=18
        centminlog
        {
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        suhosinsetup
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_suhosin_install.log"
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_suhosin_install.log"
            fi
        fi
        
        ;;
        19|ffmpeginstall)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_ffmpeg_install.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_ffmpeg_install.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_ffmpeg_install.log"
        fi
        # set_logdate
        CM_MENUOPT=19
        centminlog
        ffmpegsubmenu
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_ffmpeg_install.log"
            fi
        fi
        
        ;;
        20|nsdreinstall)
        # set_logdate
        CM_MENUOPT=20
        nsdsubmenu
        
        ;;
        21|update)
        # set_logdate
        CM_MENUOPT=21
        UALL='y'
        starttime=$(TZ=UTC date +%s.%N)
        centminlog
        {
          if [[ -d "$SCRIPT_DIR/datamanagement" && "$DATA_MENU_ENABLE" = [yY] ]]; then
            datamanager_menu
          else
            cecho "Place holder for future feature allowing Centmin Mod To Centmin Mod server data migration" $boldyellow
            cecho "Read the documentation for this menu option at https://centminmod.com/menu21-${branchname}" $boldyellow
          fi
        echo
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_data_transfer.log"
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_data_transfer.log"
        # echo "Total Data Transfer Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_data_transfer.log"
        # tail -1 "${CENTMINLOGDIR}/$(ls -Art ${CENTMINLOGDIR}/ | grep '_data_transfer.log' | tail -1)"
        ;;
        22|addwpvhost)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_wordpress_addvhost.log"
        fi
        # set_logdate
        CM_MENUOPT=22
        centminlog
        {
        site_install_run wpacctsetup
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost.log"
        site_install_status "${PIPESTATUS[@]}"
        
        ;;        
        23|cmupdatemenu)
        # set_logdate
        CM_MENUOPT=23
        updatersubmenu

        ;;
        24|exit)
        # set_logdate
        CM_MENUOPT=24
        bookmark
        break
        exit 0
        
        ;;
        
        esac
        
        done
    else
        case "$1" in
        install)
        INITIALINSTALL='y'
        export INITIALINSTALL='y'

        # skip cache update check for first time install YUM runs
        if [[ "$INITIALINSTALL" = [yY] ]]; then
            # CACHESKIP=' -C'
            CACHESKIP=""
        else
            CACHESKIP=""
        fi

        if [[ "$INITIALINSTALL" = [Yy] ]]; then
            lowmemcheck initialinstall || exit $?
        else
            lowmemcheck || exit $?
        fi
        # setramdisk
        diskalert
        cmm_php_fatal_clear
        if [[ "$PHP_INSTALL" = [yY] ]]; then php_trainer_lock_build install || exit $?; fi
        alldownloads || exit $?
        if cmm_php_fatal_pending; then
          echo
          cecho "=================================================================" $boldyellow
          cecho " PHP ${PHP_VERSION} source download/validation FAILED" $boldyellow
          cecho "=================================================================" $boldyellow
          cat "${CENTMINLOGDIR}/.cmm_install_fatal_${DT}_$$"
          echo
          cecho " PHP compilation/installation has NOT started." $boldyellow
          cecho " Fix connectivity or the PHP mirror, then simply re-run:" $boldyellow
          cecho "   ./centmin.sh install" $boldyellow
          cecho "=================================================================" $boldyellow
          echo
          rm -f "${DIR_TMP}/php-${PHP_VERSION}.tar."*
          cmm_php_fatal_clear
          exit 1
        fi
        funct_centmininstall || exit $?
        php_trainer_unlock_build
        unsetramdisk
        echo "$SCRIPT_VERSION" > /etc/centminmod-release
        echo "$SCRIPT_VERSION #`date`" >> /etc/centminmod-versionlog
        
        ;;
        addvhost)
        
        # Ctrl+C ends a direct run by the signal itself, so that a script that adds sites stops too
        trap - INT
        site_install_run funct_nginxaddvhost
        exit $?
        
        ;;
        addwpvhost)
        # menu 22: with WP_NONINTERACTIVE='y' the answers come from CMWP_* variables
        # (inc/wpsetup.inc), as tools/nvwp.sh sets them
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_wordpress_addvhost.log"
        fi
        CM_MENUOPT=22
        centminlog
        # Ctrl+C ends a direct run by the signal itself, so that a script that adds sites stops too
        trap - INT
        {
        site_install_run wpacctsetup
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost.log"
        site_install_status "${PIPESTATUS[@]}"
        exit $?
        ;;
        nsdsetup)
        
        funct_nsdsetup
        
        ;;
        nginxupgrade|nginx-update)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_nginx_upgrade.log"
        fi
        # set_logdate
        CM_MENUOPT=4
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        diskalert
        csftweaks
        
        {
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        #yumskipinstall
        if [[ "$yuminstallrun" == [yY] ]]; then
        yuminstall
        fi
        funct_nginxupgrade "$2"
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log"
        NGINX_UPGRADE_STATUS=$(( PIPESTATUS[0] != 0 ? PIPESTATUS[0] : PIPESTATUS[1] ))
        if [[ "$NGINX_UPGRADE_STATUS" -ne 0 ]]; then
            exit "$NGINX_UPGRADE_STATUS"
        fi
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log"
        echo "Total Nginx Upgrade Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_upgrade.log"
        tail -1 "${CENTMINLOGDIR}/$(ls -Art ${CENTMINLOGDIR}/ | grep 'nginx_upgrade.log' | tail -1)"
        
        ;;
        phpslot)
        php_slot_main "${@:2}"
        exit $?
        ;;
        wpcache)
        # menu 22 Cache Enabler sites: migrate to the latest Cache Enabler, or restore a backup
        {
        wpcache_main "${@:2}"
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wpcache.log"
        exit "${PIPESTATUS[0]}"
        ;;
        phpupgrade|php-update)
        
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_php_upgrade.log"
        fi
        # set_logdate
        CM_MENUOPT=5
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        diskalert
        # phpslot ext only builds or removes PECL extensions: no CSF, ccache or package setup
        # (php_slot_ext_only puts a pass-through ccache first on PATH when ccache is missing)
        [[ -n "${CMM_PHP_SLOT:-}" && "${CMM_PHP_SLOT_EXTONLY:-n}" != n ]] || csftweaks
        
        {
        cmm_php_fatal_clear
        
        if [[ "$CCACHEINSTALL" == 'y' && ( -z "${CMM_PHP_SLOT:-}" || "${CMM_PHP_SLOT_EXTONLY:-n}" = n ) ]]; then
        ccacheinstall
        fi
        
        #yumskipinstall
        if [[ "$yuminstallrun" == [yY] && ( -z "${CMM_PHP_SLOT:-}" || "${CMM_PHP_SLOT_EXTONLY:-n}" = n ) ]]; then
        yuminstall
        fi
        funct_phpupgrade "$2" || exit $?
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
        PHP_UPGRADE_STATUS=$(( PIPESTATUS[0] != 0 ? PIPESTATUS[0] : PIPESTATUS[1] ))
        if cmm_php_fatal_pending; then
            cmm_php_fatal_clear
            echo
            cecho "PHP upgrade aborted - source download/validation failed. Existing PHP was NOT modified." $boldyellow
            cecho "See ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log for the error." $boldyellow
            exit 1
        fi
        if [[ "$PHP_UPGRADE_STATUS" -ne 0 ]]; then
            exit "$PHP_UPGRADE_STATUS"
        fi
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
        echo "Total PHP Upgrade Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log"
        cat "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade.log" | grep -E -v 'checking for|checking if|checking how|checking the|checking sys|checking whether|^checking |/fpm-build/main -I|/fpm-build/libtool |/fpm-build/include -I' > "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_minimal.log"
        tail -1 "${CENTMINLOGDIR}/$(ls -Art ${CENTMINLOGDIR}/ | grep 'php_upgrade.log' | tail -1)"
        
        ;;
        php-update-all)
        
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_php_upgrade_all.log"
        fi
        # set_logdate
        CM_MENUOPT=5
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        diskalert
        csftweaks
        
        {
        cmm_php_fatal_clear
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        #yumskipinstall
        if [[ "$yuminstallrun" == [yY] ]]; then
        yuminstall
        fi
        funct_phpupgrade "$2" all || exit $?
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all.log"
        PHP_UPGRADE_STATUS=$(( PIPESTATUS[0] != 0 ? PIPESTATUS[0] : PIPESTATUS[1] ))
        if cmm_php_fatal_pending; then
            cmm_php_fatal_clear
            echo
            cecho "PHP upgrade aborted - source download/validation failed. Existing PHP was NOT modified." $boldyellow
            cecho "See ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all.log for the error." $boldyellow
            exit 1
        fi
        if [[ "$PHP_UPGRADE_STATUS" -ne 0 ]]; then
            exit "$PHP_UPGRADE_STATUS"
        fi
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all.log"
        echo "Total PHP Upgrade Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all.log"
        cat "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all.log" | grep -E -v 'checking for|checking if|checking how|checking the|checking sys|checking whether|^checking |/fpm-build/main -I|/fpm-build/libtool |/fpm-build/include -I' > "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_php_upgrade_all_minimal.log"
        tail -1 "${CENTMINLOGDIR}/$(ls -Art ${CENTMINLOGDIR}/ | grep 'php_upgrade_all.log' | tail -1)"
        
        ;;
        xcachereinstall)
        
        funct_xcachereinstall
        
        ;;
        apcreinstall)
        
        funct_apcreinstall
        
        ;;
        postgresqlmenu)
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_postgresql_menu.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_postgresql_menu.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_postgresql_menu.log"
        fi
        # set_logdate
        CM_MENUOPT=8
        centminlog
        {
        if [[ "$POSTGRESQL_MENU" == 'y' ]]; then
          postgresql_submenu
        else
          echo
          cecho "PostgreSQL Menu is disabled" $boldyellow
          echo "To enable, add to /etc/centminmod/custom_config.inc:"
          echo "POSTGRESQL_MENU='y'"
          echo
        fi
        } 2>&1 | tee -i "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_postgresql_menu.log"
        ;;
        installapc)
        
        funct_installapc
        
        ;;
        memcachedreinstall)
        
        funct_memcachedreinstall || exit $?
        
        ;;
        mariadbupgrade)
        
        mariadbsubmenu
        
        ;;
        iopinginstall)
        
        funct_installiopingcentmin
        
        ;;
        selinux)
        
        funct_selinux
        
        ;;
        logrotate)
        
        funct_logrotate
        
        ;;
        phplogrotate)
        
        funct_logphprotate
        
        ;;
        sshdport)
        
        funct_sshd
        
        ;;
        multithreadcomp|compress-update)
        
        if [ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log" ]; then
            NEWDT=$(date +"%d%m%y-%H%M%S")
            mv "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log" "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${NEWDT}_multithread_compression-install.log"
        fi
        # set_logdate
        CM_MENUOPT=17
        starttime=$(TZ=UTC date +%s.%N)
        
        centminlog
        {
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        ccacheinstall
        fi
        
        compressmenu_notice || exit $?
        funct_pigzinstall
        funct_pbzip2install
        # funct_lbzip2install
        funct_lzipinstall
        funct_plzipinstall
        zstdinstall
        lzfourinstall
        #funct_p7zipinstall
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log"
        [[ ${PIPESTATUS[0]} -eq 0 ]] || exit 1
        
        if [ "$CCACHEINSTALL" == 'y' ]; then
        
            # check if ccache installed first
            if [ -f /usr/bin/ccache ]; then
        { echo ""; source ~/.bashrc; echo "ccache stats:"; ccache -s; echo ""; } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log"
            fi
        fi
        
        endtime=$(TZ=UTC date +%s.%N)
        INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
        echo "" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log"
        echo "Total Multi-Threaded Compression Tools Install Time: $INSTALLTIME seconds" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_multithread_compression-install.log"
        
        ;;
        suhosininstall)
        suhosinsetup
        ;;
        ffmpeginstall)
        ffmpegsetup
        ;;
        nsdreinstall)
        nsdreinstall
        ;;
        update)
        UALL='y'
        cecho "Updating Nginx, PHP-FPM & Siege versions" $boldyellow
        echo
        #yumskipinstall

        if [[ "$yuminstallrun" == [yY] ]]; then
            yuminstall
        fi

        funct_nginxupgrade || exit $?
        cmm_php_fatal_clear
        funct_phpupgrade || exit $?
        checksiege
        siegeinstall

        echo ""
            cecho "--------------------------------------------------------" $boldyellow
            cecho "Check Nginx Version:" $boldyellow
            cecho "--------------------------------------------------------" $boldyellow
            nginx -V 2>&1 | fold -w 80 -s
        echo ""
            cecho "--------------------------------------------------------" $boldyellow
            cecho "Check PHP-FPM Version:" $boldyellow
            cecho "--------------------------------------------------------" $boldyellow
            php -v
        echo ""
            cecho "--------------------------------------------------------" $boldyellow
            cecho "Check Siege Benchmark Version:" $boldyellow
            cecho "--------------------------------------------------------" $boldyellow
        siege -V

        ;;
        exit)
          
        echo ""
        echo "exit"
        
        bookmark
        
        exit 0
        
        ;;
        *)
        
        # echo "$0 install"
        # echo "$0 addvhost"
        # echo "$0 nsdsetup"
        # echo "$0 nginxupgrade"
        # echo "$0 phpupgrade"
        # echo "$0 xcachereinstall"
        # echo "$0 apcreinstall"
        # echo "$0 installxcache"
        # echo "$0 installapac"
        # echo "$0 memcachedreinstall"
        # echo "$0 mariadbupgrade"
        # echo "$0 installioping"
        # echo "$0 selinux"
        # echo "$0 logrotate"
        # echo "$0 phplogrotate"
        # echo "$0 sshdport"
        # echo "$0 multithreadcomp"
        # echo "$0 suhosininstall"
        # echo "$0 ffmpeginstall"
        # echo "$0 nsdreinstall"
        # echo "$0 update"

        echo "$0 nginx-update 1.19.7"
        echo "$0 php-update 7.4.15"
        echo "$0 php-update-all 7.4.15"
        echo "$0 phpslot add 7.4.33"
        echo "$0 phpslot upgrade 7.4.33"
        echo "$0 phpslot list"
        echo "$0 phpslot switch example.com 74"
        echo "$0 phpslot switch example.com primary"
        echo "$0 phpslot remove 74"
        echo "$0 phpslot sync"
        echo "$0 phpslot ext 74"
        echo "$0 phpslot ext 74 add redis"
        echo "$0 phpslot ext 74 remove redis"
        echo "$0 compress-update"
        echo "$0 postgresqlmenu"
        echo "$0 addwpvhost"
        echo "$0 wpcache migrate example.com --dry-run"
        echo "$0 wpcache migrate example.com"
        echo "$0 wpcache restore example.com /root/centminlogs/wpcache/example.com-DATE"
        
        ;;
        esac
    fi
fi

exit 0
