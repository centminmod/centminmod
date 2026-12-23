#!/bin/bash
#######################################################
# centminmod.com cli installer
#
#######################################################
# H3: enable pipefail so `cmd1 | cmd2` exits non-zero when cmd1 fails
# (not only when cmd2 does). `set -e` / `set -u` intentionally NOT
# enabled — too disruptive for this codebase's defensive
# `[ -z "$x" ]` checking style.
set -o pipefail

# Cleanup trap: kill backgrounded children (e.g. the `tee` subshell
# spawned at line ~46 via `exec > >(tee ...)`) on INT/TERM so they
# do not continue writing to a half-finished log after the user
# aborts the installer.
trap '_rc=$?; _jobs=$(jobs -p); [ -n "$_jobs" ] && kill $_jobs 2>/dev/null; exit $_rc' INT TERM
#######################################################
# No new installs on CentOS 6/7 (EL6/EL7), checked before anything else runs:
# the locale and CA certificate fixes below already call yum on EL7. Existing
# CentOS 6/7 servers are not affected; this file only does fresh installs.
# CMM_DEV_INSTALL_EL67=y in the environment allows it, for development
# testing only:  CMM_DEV_INSTALL_EL67=y bash installer-el10.sh
el67_major=''
if [ -f /etc/system-release ] && grep -q '^Amazon Linux AMI' /etc/system-release; then
  el67_major=6
elif [ -f /etc/redhat-release ]; then
  el67_major=$(sed -n 's/.* release \([0-9][0-9]*\).*/\1/p' /etc/redhat-release | head -n 1)
fi
if [[ "$el67_major" = '6' || "$el67_major" = '7' ]]; then
  if [[ "$CMM_DEV_INSTALL_EL67" = [yY] ]]; then
    echo
    echo "WARNING: CMM_DEV_INSTALL_EL67=y: unsupported EL${el67_major} install, for development testing only"
    echo
  else
    echo
    head -n 1 /etc/redhat-release 2>/dev/null || head -n 1 /etc/system-release
    echo "New Centmin Mod installs are not supported on CentOS 6 or CentOS 7 (EL6/EL7)."
    echo "Please install on AlmaLinux or Rocky Linux 8, 9 or 10."
    echo
    exit 1
  fi
fi
unset el67_major
#######################################################
# some OS image templates are missing some locales that need to be installed
check_install_locale() {
  # test grep exit status (not output); no -q, as an early grep -q exit can
  # SIGPIPE locale -a, which pipefail then reports as a missing locale
  if ! locale -a 2>/dev/null | grep -i "en_US.UTF8" >/dev/null; then
    local os_version=$(rpm -qa yum | grep -o 'el[0-9]*')
    case "$os_version" in
      el7)
          yum install -y glibc-common
          ;;
      el8|el9)
          yum install -y glibc-langpack-en
          ;;
      el10)
          yum install -y glibc-langpack-en
          ;;
    esac
  fi
}

check_install_locale
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"
DT=$(date +"%d%m%y-%H%M%S")
exec > >(tee -a installer_${DT}.log) 2>&1
if [[ "$ARCH_CHECK" = 'aarch64' ]]; then echo; echo -e "Centmin Mod supports x86_64 CPUs only.\nARM based aarch64 CPUs not supported yet."; echo; exit 1; fi
# root-owned dir, per-run + per-process name -
# a fixed /tmp path would be a symlink-race target and would collide across
# concurrent installer runs; 0700 as install logs hold generated credentials
mkdir -p -m 700 /root/centminlogs
CMM_RC_FILE="/root/centminlogs/.cmm_installer_rc_${DT}_$$"
#######################################################
# check if Centmin Mod already installed
FIRSTYUM_FILE=""

# Only run the find command if the directory exists
if [[ -d /root/centminlogs/ ]]; then
  FIRSTYUM_FILE=$(find /root/centminlogs/ -maxdepth 1 -type f -name "firstyum_installtime_*.log" | head -n 1)
fi

if [[ -f "$FIRSTYUM_FILE" ]] || [[ -f /usr/local/src/centminmod/centmin.sh && -f /usr/local/bin/php && -f /usr/local/sbin/nginx ]]; then
  echo
  echo "error: Detected that Centmin Mod has already been installed on this system"
  echo "       You are only meant to run initial installer once"
  echo "       If you want to reinstall Centmin Mod, you need to reinstall"
  echo "       your operating system first."
  echo
  exit
fi
mkdir -p /etc/centminmod
touch /etc/centminmod/custom_config.inc
# M6: idempotent append to /etc/centminmod/custom_config.inc. Skips the
# write if the KEY=... line (anchored ^) already exists, so repeated
# runs of installer-el10.sh (recovery, golden-image regen) do not
# duplicate keys. Mirrors the commented-out template above but as a
# reusable helper.
append_config_if_missing() {
  local kv="$1"
  local key="${kv%%=*}"
  local target="${2:-/etc/centminmod/custom_config.inc}"
  if [ ! -f "$target" ] || ! grep -q "^${key}=" "$target"; then
    echo "$kv" >> "$target"
  fi
}
#if [ ! "$(grep 'CENTOS_ALPHATEST' /etc/centminmod/custom_config.inc)" ]; then
#  echo "CENTOS_ALPHATEST='y'" >> /etc/centminmod/custom_config.inc
#fi
CENTOS_ALPHATEST='y'
#######################################################
DNF_ENABLE='n'
DNF_COPR='y'
# M1: opt-in by default to the EL10 batch package installers
# (install_group4_essential_batch / install_group4_system_tools_batch).
# Without this, the batch optimisation path was dead code on fresh
# installs (custom_config.inc was sourced AFTER the invocation). The
# legacy per-package fall-through remains in place if a batch fails.
CENTOS_TEN_BATCH_INSTALL='y'
# M3: defensive default — CHECK_LXD is consulted by swap_setup() and earlier
# memory checks. Real value gets assigned later by the virt-what /
# systemd-detect-virt block (moved to run before swap_setup).
CHECK_LXD='n'
branchname='141.00beta01'
DOWNLOAD="${branchname}.zip"
LOCALCENTMINMOD_MIRROR='https://parts.centminmod.com'
CPUS=$(nproc)

FORCE_IPVFOUR='y' # curl/wget commands through script force IPv4
INSTALLDIR='/usr/local/src'
DIR_TMP='/svr-setup'
#CUR_DIR="/usr/local/src/centminmod-${branchname}"
#CM_INSTALLDIR=$CUR_DIR
#SCRIPT_DIR=$(readlink -f $(dirname ${BASH_SOURCE[0]}))
#####################################################
# Centmin Mod Git Repo URL - primary repo
# https://github.com/centminmod/centminmod
GITINSTALLED='y'
CMGIT='https://github.com/centminmod/centminmod.git'
# Gitlab backup repo 
# https://gitlab.com/centminmod/centminmod
#CMGIT='https://gitlab.com/centminmod/centminmod.git'
#####################################################
# wget renamed github
AXEL='n'
AXEL_VER='2.6'
AXEL_LINKFILE="axel-${AXEL_VER}.tar.gz"
AXEL_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/axel/v${AXEL_VER}.tar.gz"
AXEL_LINKLOCAL="https://github.com/axel-download-accelerator/axel/archive/v${AXEL_VER}.tar.gz"

#######################################################
ALTPCRE_VERSION='8.45'
ALTPCRELINKFILE="pcre-${ALTPCRE_VERSION}.tar.gz"
ALTPCRELINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/pcre/${ALTPCRELINKFILE}"

WGET_VERSION='1.20.3'
WGET_VERSION_SEVEN='1.20.3'
WGET_VERSION_EIGHT='1.25.0'
WGET_VERSION_NINE='1.25.0'
WGET_VERSION_TEN='1.25.0'
WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"

OS_PRETTY_NAME=$(cat /etc/os-release | awk -F '=' '/PRETTY_NAME/ {print $2}' | sed -e 's| (| |g' -e 's|)| |g' -e 's| Core ||g' -e 's|"||g')
CPUSPEED=$(awk -F: '/cpu MHz/{print $2}' /proc/cpuinfo | sort | uniq -c | sed -e s'|      ||g' | xargs); 
CPUMODEL=$(awk -F: '/model name/{print $2}' /proc/cpuinfo | sort | uniq -c | xargs);
###########################################################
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

###########################################################

if [ "$(id -u)" != 0 ]; then
  echo "script needs to be run as root user" >&2
  if [ "$(id -Gn | grep -o wheel)" ]; then
    echo "if using a sudo user, switch to full root first:" >&2
    echo >&2
    echo "sudo -i" >&2
  fi
  exit 1
fi

shopt -s expand_aliases
for g in "" e f; do
    alias ${g}grep="LC_ALL=C ${g}grep"  # speed-up grep, egrep, fgrep
done

CENTOSVER=$(awk '{ print $3 }' /etc/redhat-release)
CENTMINLOGDIR='/root/centminlogs'
if [ ! -d "$CENTMINLOGDIR" ]; then
  mkdir -p $CENTMINLOGDIR
fi

lets_dst_root_ca_fix() {
  if [ "$(/usr/bin/openssl version | grep '1.0.2')" ] && [ ! -z "$(grep -i 'DST Root CA X3' /etc/pki/tls/certs/ca-bundle.crt)" ]; then
    echo
    echo "Update workaround to blacklist expiring Letsencrypt DST Root CA X3 certificate..."
    echo "https://community.centminmod.com/threads/21965/"
    echo
    mkdir -p /root/tools/backup-ca-certs
    if [ -f /etc/pki/tls/certs/ca-bundle.crt ]; then
      \cp -f /etc/pki/tls/certs/ca-bundle.crt /root/tools/backup-ca-certs/ca-bundle.crt-backup
    fi
    if [[ ! -f /usr/bin/trust || ! -f /usr/bin/update-ca-trust ]]; then
      yum -q -y install ca-certificates p11-kit-trust
    fi
    if [[ -f /usr/bin/trust && -f /usr/bin/update-ca-trust ]]; then
      trust dump --filter "pkcs11:id=%c4%a7%b1%a4%7b%2c%71%fa%db%e1%4b%90%75%ff%c4%15%60%85%89%10" | openssl x509 > /etc/pki/ca-trust/source/blacklist/DST-Root-CA-X3.pem
      update-ca-trust extract
      diff /root/tools/backup-ca-certs/ca-bundle.crt-backup /etc/pki/tls/certs/ca-bundle.crt > /root/tools/backup-ca-certs/diff-ca-bundle.crt.diff
      echo "Diff check file at /root/tools/backup-ca-certs/diff-ca-bundle.crt.diff"
      echo
      echo "Check to see if DST Root CA X3 is blacklisted"
      echo "trust list | grep -C3 'DST Root CA X3' | grep -B1 'blacklisted'"
      echo
      trust list | grep -C3 'DST Root CA X3' | grep -B1 'blacklisted'
      echo
      echo "Update ca-certificates YUM package for permanent fix"
      yum -q -y update ca-certificates
      echo "Updated ca-certificates"
      yum -q history list ca-certificates
    fi
  fi
}
lets_dst_root_ca_fix

# sudo adjustment
  if [ -d /etc/sudoers.d ]; then
    if [ ! -f /etc/sudoers.d/addpaths ]; then
      touch /etc/sudoers.d/addpaths
     if [[ "$(uname -m)" = 'x86_64' ]]; then
      if ! grep -q '/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin' /etc/sudoers.d/addpaths 2>/dev/null; then
        echo "Defaults secure_path = /usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin" > /etc/sudoers.d/addpaths
      fi
    else
      if ! grep -q '/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin' /etc/sudoers.d/addpaths 2>/dev/null; then
        echo "Defaults secure_path = /usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin" > /etc/sudoers.d/addpaths
      fi
    fi

    fi
    if [ -f /etc/sudoers.d/addpaths ]; then
      chmod 0440 /etc/sudoers.d/addpaths
      # visudo -c -q
    fi
  fi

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

# Almalinux 8.8 changed GPG keys breaking YUM for <=8.7
# https://almalinux.org/blog/2023-12-20-almalinux-8-key-update/
if [[ "$ALMALINUXVER" -ge '80000' && "$ALMALINUXVER" -le '80007' ]]; then
  rpm --import https://repo.almalinux.org/almalinux/RPM-GPG-KEY-AlmaLinux
fi

# ELRepo GPG key conditional import
# Import ELRepo GPG key only if ELRepo repository is detected
# Prevents YUM/DNF failures when custom kernels or hardware drivers are installed
if rpm -qa | grep -q elrepo-release; then
  if ! rpm -q gpg-pubkey --qf '%{NAME}-%{VERSION}-%{RELEASE}\t%{SUMMARY}\n' | grep -q "elrepo.org"; then
    echo "Importing ELRepo GPG key..."
    rpm --import https://www.elrepo.org/RPM-GPG-KEY-elrepo.org
    rpm --import https://www.elrepo.org/RPM-GPG-KEY-v2-elrepo.org
  fi
fi

# Detect ELRepo kernel headers to prevent conflicts
# Web hosts may pre-install kernel-ml-headers or kernel-lt-headers from ELRepo
# which conflicts with standard kernel-headers package installation
detect_elrepo_kernel() {
  # Check for ANY ELRepo kernel development packages
  local ELREPO_PACKAGES=$(rpm -qa | grep -E "kernel-(ml|lt)-(headers|devel)")

  if [[ -n "$ELREPO_PACKAGES" ]]; then
    echo "***********************************************************************"
    echo "* Detected ELRepo kernel development packages - removing             *"
    echo "***********************************************************************"
    echo ""
    echo "Found packages:"
    echo "$ELREPO_PACKAGES" | sed 's/^/  - /'
    echo ""
    echo "These packages conflict with standard development tools:"
    echo "  - kernel-ml-headers: Only for rebuilding glibc (per ELRepo docs)"
    echo "  - kernel-ml-devel: Cannot install when kernel-ml-headers is present"
    echo "  - Same issues apply to kernel-lt variants"
    echo ""
    echo "Removing conflicting packages and proceeding with standard kernel-headers..."
    echo ""

    # Remove all conflicting packages at once
    # detect_elrepo_kernel is invoked at line 408 — long before YUMDNFBIN is
    # assigned at lines 1269/1272/1275. Hardcode dnf vs yum here based on
    # /usr/bin/dnf presence so the remove actually runs and ELREPO_KERNEL_REMOVED
    # is set truthfully (kernel-headers/kernel-devel conflicts otherwise mask
    # under --skip-broken downstream).
    if [ -f /usr/bin/dnf ]; then
      dnf remove -y kernel-ml-headers kernel-ml-devel kernel-lt-headers kernel-lt-devel 2>/dev/null
    else
      yum remove -y kernel-ml-headers kernel-ml-devel kernel-lt-headers kernel-lt-devel 2>/dev/null
    fi

    SKIP_KERNEL_HEADERS='n'  # Allow standard kernel-headers to install
    ELREPO_KERNEL_REMOVED='y'

    echo ""
    echo "[SUCCESS] ELRepo development packages removed"
    echo "[INFO] Your ELRepo kernel is still running and fully functional"
    echo "[INFO] You can install kernel-ml-devel later if needed:"
    echo "       dnf install kernel-ml-devel --enablerepo=elrepo-kernel"
    echo ""
  fi
}
detect_elrepo_kernel

# If set to yes, will abort centmin mod installation if the memory requirements are not met
# you can override this setting by setting ABORTINSTALL='n' in which case centmin mod
# install may either install successfully but very very slowly or crap out
# and fail to successfully install.
ABORTINSTALL='y'

# M4: disk-space pre-check. PHP `make` consumes ~4 GB across the source
# tree at /svr-setup and the install tree at /usr/local/src — a low-disk
# host previously failed mid-compile with a confusing build error.
# Require >= 5 GB free on the filesystem that will hold both directories.
# Respect MINDISK_OVERRIDE='y' for power users who want to skip the gate.
MINDISK_OVERRIDE="${MINDISK_OVERRIDE:-n}"
MIN_FREE_MB=5120
DISK_CHECK_PATH='/'
[ -d /usr/local/src ] && DISK_CHECK_PATH='/usr/local/src'
[ -d /svr-setup ] && DISK_CHECK_PATH='/svr-setup'
FREE_MB=$(df -BM --output=avail "$DISK_CHECK_PATH" 2>/dev/null | tail -1 | tr -dc '0-9')
if [[ "$MINDISK_OVERRIDE" != [yY] && -n "$FREE_MB" && "$FREE_MB" -lt "$MIN_FREE_MB" ]]; then
  echo
  echo "ERROR: Insufficient disk space for Centmin Mod installation."
  echo "       Path checked : $DISK_CHECK_PATH"
  echo "       Free         : ${FREE_MB} MB"
  echo "       Required min : ${MIN_FREE_MB} MB (~5 GB) for /svr-setup + /usr/local/src"
  echo "       Override with MINDISK_OVERRIDE='y' env var (not recommended)."
  echo
  exit 1
fi

#############################################################
TOTALMEM=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
TOTALMEM_T=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
TOTALMEM_SWAP=$(awk '/SwapTotal/ {print $2}' /proc/meminfo)
TOTALMEM_PHP=$(($TOTALMEM_T+$TOTALMEM_SWAP))

if [[ "$CENTOS_TEN" -eq '10' ]]; then
  if [[ "$ISMINMEM_OVERRIDE" = [yY] ]]; then
    ISMINMEM='1500000'  # 1.43GB in bytes
  else
    ISMINMEM='1730000'  # 1.7GB in bytes
  fi
  if [[ "$ISMINSWAP_OVERRIDE" = [yY] ]]; then
    ISMINSWAP='2097152'  # 2.0GB in bytes
  else
    ISMINSWAP='3774873'  # 3.6GB in bytes
  fi
elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]]; then
  if [[ "$ISMINMEM_OVERRIDE" = [yY] ]]; then
    ISMINMEM='1500000'  # 1.43GB in bytes
  else
    ISMINMEM='1730000'  # 1.7GB in bytes
  fi
  if [[ "$ISMINSWAP_OVERRIDE" = [yY] ]]; then
    ISMINSWAP='2097152'  # 2.0GB in bytes
  else
    ISMINSWAP='3774873'  # 3.6GB in bytes
  fi
elif [[ "$CENTOS_SEVEN" -eq '7' ]]; then
  ISMINMEM='922624'  # 900MB in bytes
  ISMINSWAP='2097152'  # 2GB in bytes
else
  ISMINMEM='262144'  # 256MB in bytes
  ISMINSWAP='524288'  # 512MB in bytes
fi

#########################################################
# EL10 BATCH OPTIMIZATION: Group 4A - Essential Prerequisites
# Batch install essential packages before main operations
# Reduces individual DNF calls for: bc, tar, glibc-langpack-en
# Estimated time savings: 20-30 seconds
#########################################################
install_group4_essential_batch() {
  if [[ "$CENTOS_TEN" -eq '10' ]] && [[ "$CENTOS_TEN_BATCH_INSTALL" = [yY] ]]; then
    echo "*************************************************"
    echo "* Installing EL10 essential prerequisites (batch)"
    echo "*************************************************"

    local missing_pkgs=""
    local batch_start=$(date +%s)

    # Check which packages need installation
    locale -a 2>/dev/null | grep -i "en_US.UTF8" >/dev/null || missing_pkgs+=" glibc-langpack-en"
    [[ "$(rpm -qa bc | grep -o 'bc')" != 'bc' ]] && missing_pkgs+=" bc"
    [[ ! -f /usr/bin/tar ]] && missing_pkgs+=" tar"

    if [[ -n "$missing_pkgs" ]]; then
      echo "----------------------------------------------------------------------------------"
      echo "Installing: ${missing_pkgs}"
      echo "----------------------------------------------------------------------------------"
      yum -y -q install${missing_pkgs}

      local batch_end=$(date +%s)
      local batch_duration=$((batch_end - batch_start))
      echo "----------------------------------------------------------------------------------"
      echo "* Group 4A batch completed (${batch_duration}s)"
      echo "----------------------------------------------------------------------------------"
      GROUP4A_INSTALLED='y'
    else
      echo "* All Group 4A packages already installed"
      GROUP4A_INSTALLED='y'
    fi
    echo "*************************************************"
  fi
}

# Execute Group 4A batch installation
install_group4_essential_batch

#############################################################
# Formulas
if [[ "$GROUP4A_INSTALLED" != 'y' ]]; then
  if [[ "$(rpm -qa bc | grep -o 'bc')" != 'bc' ]]; then
    yum -y -q install bc
  fi
fi
if [[ ! -f /.dockerenv ]]; then
  if [[ ! -f /usr/bin/expr ]]; then
    yum -y -q install coreutils --allowerasing
  fi
else
  if rpm -q coreutils-single >/dev/null 2>&1; then
    echo "coreutils-single package is already installed. expr command should be available."
    yum -y install coreutils --allowerasing
  elif rpm -q coreutils >/dev/null 2>&1; then
    echo "coreutils package is already installed. expr command should be available."
  else
    if [[ ! -f /usr/bin/expr ]]; then
      if yum -y -q install coreutils-single >/dev/null 2>&1; then
        echo "coreutils-single package installed successfully."
        yum -y install coreutils --allowerasing
      else
        echo "Failed to install coreutils-single package. Attempting to install coreutils package..."
        if yum -y -q install coreutils --allowerasing >/dev/null 2>&1; then
          echo "coreutils package installed successfully."
        else
          echo "Failed to install coreutils package."
          exit 1
        fi
      fi
    fi
  fi
fi
TOTALMEMMB=`echo "scale=0;$TOTALMEM/1024" | bc`
ISMINMEMMB=`echo "scale=0;$ISMINMEM/1024" | bc`
ISMINSWAPMB=`echo "scale=0;$ISMINSWAP/1024" | bc`
CHECKMINMEM=`expr $TOTALMEM_T \< $ISMINMEM`

#############################################################
lowmemcheck() {
  # Check memory and swap threshold
  if [ "$CHECKMINMEM" == "1" ]; then
    if [ "$TOTALMEM_SWAP" -lt "$ISMINSWAP" ]; then
      CPUS='1'
      MAKETHREADS=" -j$CPUS"
      echo ""
      if [[ "$CENTOS_TEN" -eq '10' ]]; then
        echo "For EL10 operating system the minimum and recommended memory requirements have increased"
        echo "Minimum: 2GB memory with 4GB swap disk"
        echo "Recommended: 4GB memory with 4GB swap disk"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]]; then
        echo "For EL8 and EL9 operating system the minimum and recommended memory requirements have increased"
        echo "Minimum: 2GB memory with 4GB swap disk"
        echo "Recommended: 4GB memory with 4GB swap disk"
      fi
      echo -e "Warning: physically installed memory and swap too low for Centmin Mod\\nInstallation [Installed: $TOTALMEMMB MB < $ISMINMEMMB MB memory and $ISMINSWAPMB MB < $ISMINSWAPMB MB swap (recommended minimum)]\\n"
      if [ "$ABORTINSTALL" == 'y' ]; then
        echo "aborting install..."
        sleep 20
        exit
      fi
    else
      echo ""
      echo -e "Ok: swap is sufficient for Centmin Mod installation despite low memory\\nInstallation [Installed: $TOTALMEMMB MB < $ISMINMEMMB MB memory, but $TOTALMEM_SWAP MB >= $ISMINSWAPMB MB total swap]\\n"
    fi
  else
    echo ""
    echo -e "Ok: physically installed memory is sufficient for Centmin Mod\\nInstallation [Installed: $TOTALMEMMB MB >= $ISMINMEMMB MB memory]\\n"
  fi
}

swap_setup() {
# swap file detection and setup routine add a 4GB swap file
# to servers without swap setup and non-openvz based as a
# precaution for low memory vps systems <2GB which require
# memory intensive initial install and running i.e. php fileinfo
# extension when enabled via PHPFINFO='y' need more memory ~2GB
# on <2GB systems this can be a problem without a swap file as
# an additional memory buffer

FINDSWAPSIZE=$(free -m | awk '/Swap: / {print $2}' | head -n1)

# if free -m output swap size = 0, create a 4GB swap file for
# non-openvz systems or if less than 2GB of memory and swap
# smaller than 4GB on non-openvz systems, create a 4GB additional
# swap file
if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
  if [[ "$ISMINSWAP_OVERRIDE" = [yY] && "$FINDSWAPSIZE" -eq '0' && ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] && ! -f /swapfile ]] || [[ "$ISMINSWAP_OVERRIDE" = [yY] && "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -le '2097152' && "$FINDSWAPSIZE" -le '2047' && ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] && ! -f /swapfile ]]; then
    {
      echo
      free -m
      echo
      if [[ "$ISMINSWAP_OVERRIDE" = [yY] ]]; then
        echo "create 2GB swap file";
        dd_size=2048
        fallocate_size=2
      else
        echo "create 4GB swap file";
        dd_size=4096
        fallocate_size=4
      fi
      if [[ "$(df -hT | grep -wE 'xfs|ext4')" || "$(virt-what | grep -o lxc)" = 'lxc' ]]; then
        dd if=/dev/zero of=/swapfile bs=1M count=$((fallocate_size*1024));
      else
        fallocate -l ${fallocate_size}G /swapfile
      fi
      ls -lah /swapfile;
      mkswap /swapfile;
      swapon /swapfile;
      chown root:root /swapfile;
      chmod 0600 /swapfile;
      swapon -s;
      echo "/swapfile swap swap defaults 0 0" >> /etc/fstab;
      mount -a;
      free -m
      echo
    } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_swapsetup_installer_${DT}.log"
  elif [[ "$FINDSWAPSIZE" -eq '0' && ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] && ! -f /swapfile ]] || [[ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -le '2097152' && "$FINDSWAPSIZE" -le '4096' && ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] && ! -f /swapfile ]]; then
    {
      echo
      free -m
      echo
      if [[ "$ISMINSWAP_OVERRIDE" = [yY] ]]; then
        echo "create 2GB swap file";
        dd_size=2048
        fallocate_size=2
      else
        echo "create 4GB swap file";
        dd_size=4096
        fallocate_size=4
      fi
      if [[ "$(df -hT | grep -wE 'xfs|ext4')" || "$(virt-what | grep -o lxc)" = 'lxc' ]]; then
        dd if=/dev/zero of=/swapfile bs=1M count=$((fallocate_size*1024));
      else
        fallocate -l ${fallocate_size}G /swapfile
      fi
      ls -lah /swapfile;
      mkswap /swapfile;
      swapon /swapfile;
      chown root:root /swapfile;
      chmod 0600 /swapfile;
      swapon -s;
      echo "/swapfile swap swap defaults 0 0" >> /etc/fstab;
      mount -a;
      free -m
      echo
    } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_swapsetup_installer_${DT}.log"
  elif [[ "$FINDSWAPSIZE" -eq '0' && ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] && -f /swapfile && "$(grep '/swapfile' /etc/fstab)" ]] || [[ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -le '2097152' && "$FINDSWAPSIZE" -le '4096' && ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] && -f /swapfile && "$(grep '/swapfile' /etc/fstab)" ]]; then
    {
      echo
      free -mlt
      echo
      echo "re-create 4GB swap file";
      swapoff /swapfile
      if [[ "$(df -hT | grep -wE 'xfs|ext4')" || "$(virt-what | grep -o lxc)" = 'lxc' ]]; then
        dd if=/dev/zero of=/swapfile bs=1M count=4096;
      else
        fallocate -l 4G /swapfile
      fi
      ls -lah /swapfile;
      mkswap /swapfile;
      swapon /swapfile;
      chown root:root /swapfile;
      chmod 0600 /swapfile;
      swapon -s;
      # echo "/swapfile swap swap defaults 0 0" >> /etc/fstab;
      mount -a;
      free -mlt
      echo
    } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_swapsetup_installer_${DT}.log"
  fi
elif [[ "$FINDSWAPSIZE" -eq '0' && ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] && -f /swapfile && "$(grep '/swapfile' /etc/fstab)" ]] || [[ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -le '1048576' && "$FINDSWAPSIZE" -le '512' && ! -f /proc/user_beancounters && "$CHECK_LXD" != [yY] && -f /swapfile && "$(grep '/swapfile' /etc/fstab)" ]]; then
    {
    echo
    free -mlt
    echo
    echo "re-create 4GB swap file";
    swapoff /swapfile
    if [[ "$(df -hT | grep -wE 'xfs|ext4')" || "$(virt-what | grep -o lxc)" = 'lxc' ]]; then
        dd if=/dev/zero of=/swapfile bs=1M count=4096;
    else
        fallocate -l 4G /swapfile
    fi
    ls -lah /swapfile;
    mkswap /swapfile;
    swapon /swapfile;
    chown root:root /swapfile;
    chmod 0600 /swapfile;
    swapon -s;
    # echo "/swapfile swap swap defaults 0 0" >> /etc/fstab;
    mount -a;
    free -mlt
    echo
    } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_swapsetup_installer_${DT}.log"
fi
# Recalculate swap after potential swap file creation
TOTALMEM_SWAP=$(awk '/SwapTotal/ {print $2}' /proc/meminfo)
}

# M3: virt-what install + CHECK_LXD detection MUST run before swap_setup —
# swap_setup() references $CHECK_LXD and `virt-what | grep -o lxc` in its
# guard conditions. Previously this block lived after swap_setup, so on
# fresh installs $CHECK_LXD was empty and `virt-what` errored
# `command not found`, bypassing the container-aware swap protection.
if [ ! -f /usr/sbin/virt-what ]; then
  yum -q -y install virt-what
fi

if [[ ! -f /proc/user_beancounters ]]; then
    if [[ -f /usr/bin/systemd-detect-virt && "$(/usr/bin/systemd-detect-virt)" = 'lxc' ]]; then
        CHECK_LXD='y'
    elif [[ -f $(which virt-what) ]]; then
        VIRT_WHAT_OUTPUT=$(virt-what | xargs)
        if [[ $VIRT_WHAT_OUTPUT == *'openvz'* ]]; then
            CHECK_LXD='n'
        elif [[ $VIRT_WHAT_OUTPUT == *'lxc'* ]]; then
            CHECK_LXD='y'
        fi
    fi
fi

swap_setup
lowmemcheck

# check for Docker environment to skip grub routines
if [[ ! -f /.dockerenv && "$CHECK_LXD" != 'y' ]]; then
  # earlier selinux check for el9 systems
  SELINUX_STATUS=$(getenforce)
  if [ -f /etc/default/grub ]; then
    SELINUX_STATUS_GRUB=$(grep 'selinux=0' /etc/default/grub)
  else
    SELINUX_STATUS_GRUB=""
  fi
  if [[ "$CENTOS_TEN" -eq '10' ]] && [[ -z "$SELINUX_STATUS_GRUB" ]]; then
    echo "Detected SELinux NOT disabled for EL9"
    echo "Adding selinux=0 to Kernel GRUB_CMDLINE_LINUX line in /etc/default/grub"
    echo
    # https://access.redhat.com/documentation/en-us/red_hat_enterprise_linux/9/html/using_selinux/changing-selinux-states-and-modes_using-selinux#Enabling_and_Disabling_SELinux-Disabling_SELinux_changing-selinux-states-and-modes
    if [ ! "$(rpm -qa grubby | grep grubby)" ]; then
      yum -y install grubby
    fi
    echo "grubby --update-kernel ALL --args selinux=0"
    grubby --update-kernel ALL --args selinux=0
    # M2: defensively sync selinux=0 into /etc/default/grub so the
    # SELINUX_STATUS_GRUB grep re-check at line 760 stays idempotent
    # across re-runs (grubby writes BLS entries under /boot/loader/
    # entries/ on EL10 and may or may not also touch /etc/default/grub
    # depending on bootloader configuration). grubby remains the
    # authoritative kernel-arg writer (RH-recommended per the doc link
    # above).
    if [ -f /etc/default/grub ] && ! grep -q 'selinux=0' /etc/default/grub; then
      sed -i '/^GRUB_CMDLINE_LINUX=/ s/"$/ selinux=0"/' /etc/default/grub
    fi
    echo
    grep '^GRUB_CMDLINE_LINUX=' /etc/default/grub
    echo
    echo "Added selinux=0 to Kernel GRUB_CMDLINE_LINUX line in /etc/default/grub to disable SELinux"
    echo "This is the right way to disable SELinux in future as other run-time methods deprecated"
    echo "If you intend to use own custom Linux Kernels i.e. ELRepo, ensure you have selinux=0 set"
    echo "Please reboot system to disable SELinux then install Centmin Mod"
    exit
  fi
  if [[ "$CENTOS_NINE" -eq '9' ]] && [[ -z "$SELINUX_STATUS_GRUB" ]]; then
    echo "Detected SELinux NOT disabled for EL9"
    echo "Adding selinux=0 to Kernel GRUB_CMDLINE_LINUX line in /etc/default/grub"
    echo
    # https://access.redhat.com/documentation/en-us/red_hat_enterprise_linux/9/html/using_selinux/changing-selinux-states-and-modes_using-selinux#Enabling_and_Disabling_SELinux-Disabling_SELinux_changing-selinux-states-and-modes
    if [ ! "$(rpm -qa grubby | grep grubby)" ]; then
      yum -y install grubby
    fi
    echo "grubby --update-kernel ALL --args selinux=0"
    grubby --update-kernel ALL --args selinux=0
    # M2: defensively sync selinux=0 into /etc/default/grub so the
    # SELINUX_STATUS_GRUB grep re-check at line 760 stays idempotent
    # across re-runs (grubby writes BLS entries under /boot/loader/
    # entries/ on EL9 and may or may not also touch /etc/default/grub
    # depending on bootloader configuration). grubby remains the
    # authoritative kernel-arg writer (RH-recommended per the doc link
    # above).
    if [ -f /etc/default/grub ] && ! grep -q 'selinux=0' /etc/default/grub; then
      sed -i '/^GRUB_CMDLINE_LINUX=/ s/"$/ selinux=0"/' /etc/default/grub
    fi
    echo
    grep '^GRUB_CMDLINE_LINUX=' /etc/default/grub
    echo
    echo "Added selinux=0 to Kernel GRUB_CMDLINE_LINUX line in /etc/default/grub to disable SELinux"
    echo "This is the right way to disable SELinux in future as other run-time methods deprecated"
    echo "If you intend to use own custom Linux Kernels i.e. ELRepo, ensure you have selinux=0 set"
    echo "Please reboot system to disable SELinux then install Centmin Mod"
    exit
  fi
  if [[ "$CENTOS_EIGHT" -eq '8' ]] && [[ -z "$SELINUX_STATUS_GRUB" ]]; then
    echo "Detected SELinux NOT disabled for EL8"
    echo "Adding selinux=0 to Kernel GRUB_CMDLINE_LINUX line in /etc/default/grub"
    if [ -f /etc/default/grub ]; then
      sed -i '/^GRUB_CMDLINE_LINUX=/ s/"$/ selinux=0"/' /etc/default/grub
      grep '^GRUB_CMDLINE_LINUX=' /etc/default/grub
    fi
    echo "Regenerating GRUB2 configuration"
    if [ ! -f /usr/sbin/grub2-mkconfig ]; then
      echo "/usr/sbin/grub2-mkconfig not found"
      echo "installing grub2-tools"
      yum -y install grub2-tools
    fi
    if [ -d /sys/firmware/efi ]; then
      # UEFI-based systems
      if [ -f /etc/almalinux-release ] && [ -f /boot/efi/EFI/almalinux/grub.cfg ]; then
        # AlmaLinux OS
        echo "grub2-mkconfig -o /boot/efi/EFI/almalinux/grub.cfg"
        grub2-mkconfig -o /boot/efi/EFI/almalinux/grub.cfg
      elif [ -f /etc/rocky-release ] && [ -f /boot/efi/EFI/rocky/grub.cfg ]; then
        # Rocky Linux
        echo "grub2-mkconfig -o /boot/efi/EFI/rocky/grub.cfg"
        grub2-mkconfig -o /boot/efi/EFI/rocky/grub.cfg
      elif [ -f /etc/oracle-release ] && [ -f /boot/efi/EFI/oracle/grub.cfg ]; then
        # Oracle Linux
        echo "grub2-mkconfig -o /boot/efi/EFI/oracle/grub.cfg"
        grub2-mkconfig -o /boot/efi/EFI/oracle/grub.cfg
      elif [ -f /etc/vzlinux-release ] && [ -f /boot/efi/EFI/vzlinux/grub.cfg ]; then
        # VzLinux
        echo "grub2-mkconfig -o /boot/efi/EFI/vzlinux/grub.cfg"
        grub2-mkconfig -o /boot/efi/EFI/vzlinux/grub.cfg
      elif [ -f /etc/circle-release ] && [ -f /boot/efi/EFI/circle/grub.cfg ]; then
        # Circle Linux
        echo "grub2-mkconfig -o /boot/efi/EFI/circle/grub.cfg"
        grub2-mkconfig -o /boot/efi/EFI/circle/grub.cfg
      elif [ -f /etc/navylinux-release ] && [ -f /boot/efi/EFI/navylinux/grub.cfg ]; then
        # Navy Linux
        echo "grub2-mkconfig -o /boot/efi/EFI/navylinux/grub.cfg"
        grub2-mkconfig -o /boot/efi/EFI/navylinux/grub.cfg
      elif [ -f /boot/efi/EFI/centos/grub.cfg ]; then
        # CentOS Stream
        echo "grub2-mkconfig -o /boot/efi/EFI/centos/grub.cfg"
        grub2-mkconfig -o /boot/efi/EFI/centos/grub.cfg
      else
      echo "GRUB2 configuration file not found for your distribution. Please check the file paths and update the  script accordingly."
        exit 1
      fi
    else
      # BIOS-based systems
      if [ -f /boot/grub2/grub.cfg ]; then
        echo "grub2-mkconfig -o /boot/grub2/grub.cfg"
        grub2-mkconfig -o /boot/grub2/grub.cfg
      else
      echo "GRUB2 configuration file not found for your distribution. Please check the file paths and update the  script accordingly."
        exit 1
      fi
    fi
    echo "Added selinux=0 to Kernel GRUB_CMDLINE_LINUX line in /etc/default/grub to disable SELinux"
    echo "This is the right way to disable SELinux in future as other run-time methods deprecated"
    echo "If you intend to use own custom Linux Kernels i.e. ELRepo, ensure you have selinux=0 set"
    echo "Please reboot system to disable SELinux then install Centmin Mod"
    exit
  fi
fi

# set el10 to utf8mb4 charset for MariaDB 10.11
if [[ "$CENTOS_TEN" -eq '10' ]]; then
  #echo "DEVTOOLSETTEN='n'" >> /etc/centminmod/custom_config.inc
  #echo "DEVTOOLSETELEVEN='n'" >> /etc/centminmod/custom_config.inc
  #echo "DEVTOOLSETTWELVE='y'" >> /etc/centminmod/custom_config.inc
  append_config_if_missing "SET_DEFAULT_MYSQLCHARSET='utf8mb4'"
  append_config_if_missing "SELFSIGNEDSSL_ECDSA='y'"
  if [[ "$ISMINMEM_OVERRIDE" = [yY] && "$ISMINSWAP_OVERRIDE" = [yY] ]]; then
    append_config_if_missing "PHPFINFO='n'"
  else
    append_config_if_missing "PHPFINFO='y'"
  fi
  append_config_if_missing "PHP_OVERWRITECONF='n'"
  append_config_if_missing "PYTHON_INSTALL_ALTERNATIVES='y'"
fi
# set el9 to utf8mb4 charset for MariaDB 10.11
if [[ "$CENTOS_NINE" -eq '9' ]]; then
  #echo "DEVTOOLSETTEN='n'" >> /etc/centminmod/custom_config.inc
  #echo "DEVTOOLSETELEVEN='n'" >> /etc/centminmod/custom_config.inc
  #echo "DEVTOOLSETTWELVE='y'" >> /etc/centminmod/custom_config.inc
  append_config_if_missing "SET_DEFAULT_MYSQLCHARSET='utf8mb4'"
  append_config_if_missing "SELFSIGNEDSSL_ECDSA='y'"
  if [[ "$ISMINMEM_OVERRIDE" = [yY] && "$ISMINSWAP_OVERRIDE" = [yY] ]]; then
    append_config_if_missing "PHPFINFO='n'"
  else
    append_config_if_missing "PHPFINFO='y'"
  fi
  append_config_if_missing "PHP_OVERWRITECONF='n'"
  append_config_if_missing "PYTHON_INSTALL_ALTERNATIVES='y'"
fi
# set el8 defaults (utf8mb4 charset for MariaDB 10.11)
if [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  #echo "DEVTOOLSETTEN='n'" >> /etc/centminmod/custom_config.inc
  #echo "DEVTOOLSETELEVEN='n'" >> /etc/centminmod/custom_config.inc
  #echo "DEVTOOLSETTWELVE='y'" >> /etc/centminmod/custom_config.inc
  append_config_if_missing "SET_DEFAULT_MYSQLCHARSET='utf8mb4'"
  append_config_if_missing "SELFSIGNEDSSL_ECDSA='y'"
  if [[ "$ISMINMEM_OVERRIDE" = [yY] && "$ISMINSWAP_OVERRIDE" = [yY] ]]; then
    append_config_if_missing "PHPFINFO='n'"
  else
    append_config_if_missing "PHPFINFO='y'"
  fi
  append_config_if_missing "PHP_OVERWRITECONF='n'"
  append_config_if_missing "PYTHON_INSTALL_ALTERNATIVES='y'"
fi
# set el7 defaults
if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
  append_config_if_missing "DEVTOOLSETTEN='n'"
  append_config_if_missing "DEVTOOLSETELEVEN='y'"
  append_config_if_missing "SELFSIGNEDSSL_ECDSA='y'"
  append_config_if_missing "PHP_OVERWRITECONF='n'"
fi

# el8+ dnf/yum speed tweaks
if [[ -f /etc/dnf/dnf.conf && "$CPUS" -ge '2' ]]; then
  echo "Optimizing /etc/dnf/dnf.conf settings"
  if [[ "$CPUS" -eq '2' ]]; then
    max_dnf_downloads=4
  elif [[ "$CPUS" -eq '3' ]]; then
    max_dnf_downloads=4
  elif [[ "$CPUS" -eq '4' ]]; then
    max_dnf_downloads=6
  elif [[ "$CPUS" -eq '5' ]]; then
    max_dnf_downloads=6
  elif [[ "$CPUS" -eq '6' ]]; then
    max_dnf_downloads=6
  elif [[ "$CPUS" -eq '7' ]]; then
    max_dnf_downloads=7
  elif [[ "$CPUS" -eq '8' ]]; then
    max_dnf_downloads=8
  elif [[ "$CPUS" -eq '9' ]]; then
    max_dnf_downloads=9
  elif [[ "$CPUS" -ge '10' ]]; then
    max_dnf_downloads=10
  fi
  if [[ ! "$(grep 'max_parallel_downloads' /etc/dnf/dnf.conf)" ]]; then
    echo "max_parallel_downloads=$max_dnf_downloads" >> /etc/dnf/dnf.conf
  elif [[ "$(grep 'max_parallel_downloads' /etc/dnf/dnf.conf)" ]]; then
    sed -i "s|max_parallel_downloads=.*|max_parallel_downloads=$max_dnf_downloads|" /etc/dnf/dnf.conf
  fi
  # fastestmirror is not forced: distro mirrorlists and EPEL metalinks are
  # already geo-sorted, and it pings every mirror (368 for EPEL) on each refresh
  dnf -y update --refresh
elif [[ -f /etc/dnf/dnf.conf && "$CPUS" -eq '1' ]]; then
  echo "Optimizing /etc/dnf/dnf.conf settings"
  dnf -y update --refresh
fi

# EL10 moved nft_compat/xt_conntrack/xt_multiport into kernel-modules-extra,
# which CSF needs to load any rule. When the running kernel is from an older
# EL10 point release than the repos (e.g. a 10.2 kernel after the update above
# pulled 10.3), kernel-modules-extra for it is gone from the repos and CSF/lfd
# fail until a reboot into the newer kernel - and CSF 16.32 keeps failing at
# boot on the stale csf.error. Stop here like the SELinux reboot above.
el10_csf_kmods_available() {
  local kdir kmod
  kdir="/lib/modules/${1:-$(uname -r)}"
  [ -f "$kdir/modules.dep" ] || return 0  # fail open: cannot tell
  for kmod in nft_compat xt_conntrack xt_multiport; do
    grep -qE "/${kmod}\.ko(\.xz)?:" "$kdir/modules.dep" || grep -qE "/${kmod}\.ko$" "$kdir/modules.builtin" 2>/dev/null || return 1
  done
}
if [[ "$CENTOS_TEN" -eq '10' && ! -f /.dockerenv && "$CHECK_LXD" != 'y' ]] && ! el10_csf_kmods_available; then
  dnf -y install "kernel-modules-extra-$(uname -r)" || dnf -y install kernel-modules-extra
  if ! el10_csf_kmods_available; then
    echo
    echo "Running kernel $(uname -r) lacks nft_compat, xt_conntrack or xt_multiport,"
    echo "which CSF firewall needs, and kernel-modules-extra for it is not in the enabled repos."
    echo "Installed: $(rpm -q kernel-modules-extra | tr '\n' ' ')"
    echo "Default boot kernel: $(grubby --default-kernel 2>/dev/null)"
    echo "Please reboot into the newest kernel then install Centmin Mod"
    exit
  fi
fi
# The update above can also add a newer kernel without kernel-modules-extra
# when none was installed before it. CSF runs on the current kernel, but on the
# first boot into the new one iptables.service fails until CSF installs the
# package itself. Install it for the default boot kernel now (only warn on a
# failure: the running kernel has what CSF needs)
if [[ "$CENTOS_TEN" -eq '10' && ! -f /.dockerenv && "$CHECK_LXD" != 'y' ]]; then
  el10_boot_kver=$(grubby --default-kernel 2>/dev/null)
  el10_boot_kver=${el10_boot_kver#/boot/vmlinuz-}
  if [[ -n "$el10_boot_kver" && "$el10_boot_kver" != "$(uname -r)" ]] && ! el10_csf_kmods_available "$el10_boot_kver"; then
    dnf -y install "kernel-modules-extra-$el10_boot_kver" || echo "Warning: kernel-modules-extra-$el10_boot_kver did not install; CSF needs it after a reboot into that kernel"
  fi
fi

if [[ "$CENTOS_ALPHATEST" != [yY] && "$CENTOS_TEN" -eq '10' ]] || [[ "$CENTOS_ALPHATEST" != [yY] && "$CENTOS_EIGHT" -eq '8' ]] || [[ "$CENTOS_ALPHATEST" != [yY] && "$CENTOS_NINE" -eq '9' ]]; then
  if [[ "$ORACLELINUX_TEN" -eq '10' ]]; then
    label_os=OracleLinux
    label_os_ver=10
    label_prefix='https://community.centminmod.com/forums/31/'
  elif [[ "$ROCKYLINUX_TEN" -eq '10' ]]; then
    label_os=RockyLinux
    label_os_ver=10
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=84'
  elif [[ "$ALMALINUX_TEN" -eq '10' ]]; then
    label_os=AlmaLinux
    label_os_ver=10
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=83'
  elif [[ "$ORACLELINUX_NINE" -eq '9' ]]; then
    label_os=OracleLinux
    label_os_ver=9
    label_prefix='https://community.centminmod.com/forums/31/'
  elif [[ "$ROCKYLINUX_NINE" -eq '9' ]]; then
    label_os=RockyLinux
    label_os_ver=9
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=84'
  elif [[ "$ALMALINUX_NINE" -eq '9' ]]; then
    label_os=AlmaLinux
    label_os_ver=9
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=83'
  elif [[ "$ORACLELINUX_EIGHT" -eq '8' ]]; then
    label_os=OracleLinux
    label_os_ver=8
    label_prefix='https://community.centminmod.com/forums/31/'
  elif [[ "$ROCKYLINUX_EIGHT" -eq '8' ]]; then
    label_os=RockyLinux
    label_os_ver=8
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=84'
  elif [[ "$ALMALINUX_EIGHT" -eq '8' ]]; then
    label_os=AlmaLinux
    label_os_ver=8
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=83'
  elif [[ "$CENTOS_TEN" = '10' ]]; then
    label_os_ver=10
    label_os=CentOS
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=81'
  elif [[ "$CENTOS_NINE" = '9' ]]; then
    label_os_ver=9
    label_os=CentOS
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=81'
  elif [[ "$CENTOS_EIGHT" = '8' ]]; then
    label_os_ver=8
    label_os=CentOS
    label_prefix='https://community.centminmod.com/forums/31/?prefix_id=81'
  fi
  echo
  echo "$label_os ${label_os_ver} is currently not supported by Centmin Mod, please use CentOS 7.9+"
  echo "To follow EL${label_os_ver} compatibility for CentOS ${label_os_ver} / AlmaLinux ${label_os_ver} read thread at:"
  echo "https://community.centminmod.com/threads/18372/"
  echo "You can read CentOS 8 specific discussions via prefix tag link at:"
  echo "$label_prefix"
  exit 1
  echo
fi

if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
  WGET_VERSION=$WGET_VERSION_SEVEN
  WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
  WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"
fi
if [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  echo "EL${label_os_ver} Install Dependencies Start..."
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

  # disable native CentOS 8 AppStream repo based nginx, php & oracle mysql packages
  if [[ "$CENTOS_TEN" -eq '10' ]]; then
    yum -q -y module disable nginx mariadb mysql php redis:5
  else
    yum -q -y module disable nginx mariadb mysql php redis:5
  fi

  # install missing dependencies specific to CentOS 8
  # for csf firewall installs
  # if [ ! -f /usr/share/perl5/vendor_perl/Math/BigInt.pm ]; then
  #   echo "EL8 CSF Firewall dependency"
  #   yum -q -y install perl-Math-BigInt
  # fi
fi
if [[ "$CENTOS_TEN" -eq '10' ]]; then
  echo "EL${label_os_ver} Install Dependencies Start..."
  WGET_VERSION=$WGET_VERSION_TEN
  WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
  WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"

  if [ "$(yum repolist all | grep -ow 'ol9_codeready_builder')" ]; then
    # oracle linux 9
    reponame_powertools=ol9_codeready_builder
  else
    # enable CentOS 9 crb repo for -devel packages
    reponame_powertools=crb
  fi

  if [ ! -f /usr/bin/yum-config-manager ]; then
    yum -q -y install yum-utils tar
    yum-config-manager --enable $reponame_powertools
  elif [ -f /usr/bin/yum-config-manager ]; then
    yum-config-manager --enable $reponame_powertools
  fi
fi
if [[ "$CENTOS_NINE" -eq '9' ]]; then
  echo "EL${label_os_ver} Install Dependencies Start..."
  WGET_VERSION=$WGET_VERSION_NINE
  WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
  WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"

  if [ "$(yum repolist all | grep -ow 'ol9_codeready_builder')" ]; then
    # oracle linux 9
    reponame_powertools=ol9_codeready_builder
  else
    # enable CentOS 9 crb repo for -devel packages
    reponame_powertools=crb
  fi

  if [ ! -f /usr/bin/yum-config-manager ]; then
    yum -q -y install yum-utils tar
    yum-config-manager --enable $reponame_powertools
  elif [ -f /usr/bin/yum-config-manager ]; then
    yum-config-manager --enable $reponame_powertools
  fi

  # disable native CentOS 9 AppStream repo based nginx, php & oracle mysql packages
  # yum -q -y module disable nginx mariadb mysql php redis:6

  # install missing dependencies specific to CentOS 9
  # for csf firewall installs
  # if [ ! -f /usr/share/perl5/vendor_perl/Math/BigInt.pm ]; then
  #   echo "EL9 CSF Firewall dependency"
  #   yum -q -y install perl-Math-BigInt
  # fi
fi

#################################################################
# Optimized AMD EPYC CPU Detection Function
# Replaces 35+ grep calls with single awk read for 20-50x performance
# Covers 6 AMD EPYC families: Naples, Rome, Milan, Milan-X, Genoa, Bergamo, Siena
# ~70 processor models across 4 generations
#################################################################
detect_amd_epyc_cpus() {
  # Validate /proc/cpuinfo accessibility
  if [[ ! -r /proc/cpuinfo ]]; then
    echo "0"
    return 1
  fi

  # Single awk read - exits after FIRST model name (multi-core safe)
  local cpu_model=$(awk -F': ' '/model name/ {print $2; exit}' /proc/cpuinfo 2>/dev/null)

  # Handle empty result
  if [[ -z "$cpu_model" ]]; then
    echo "0"
    return 1
  fi

  # Only process AMD EPYC processors
  # L9: SKU lookup table below currently covers Naples / Rome / Milan /
  # Milan-X / Genoa / Bergamo / Siena. Newer EPYC generations (Turin
  # 9005 and later) will fall through to `*) echo "0"` and lose the
  # intended CPUS cap. Refresh the case arms when new generations land.
  if [[ "$cpu_model" =~ "AMD EPYC" ]]; then
    # Extract model number
    local model_num=$(echo "$cpu_model" | grep -o 'EPYC [0-9A-Z]\+' | awk '{print $2}')
    local total_cpus=$(grep -c "processor" /proc/cpuinfo)

    case "$model_num" in
      # Naples (1st Gen)
      7601|7551|7551P|7501|7501P|7451|7401|7401P) [[ "$total_cpus" -ge '12' ]] && echo "12" || echo "0" ;;
      7371) [[ "$total_cpus" -ge '8' ]] && echo "8" || echo "0" ;;
      # Rome (2nd Gen)
      7272|7282|7302|7352|7402|7452|7502|7532|7542) [[ "$total_cpus" -ge '16' ]] && echo "16" || echo "0" ;;
      7552) [[ "$total_cpus" -ge '16' ]] && echo "24" || echo "0" ;;
      7642|7662|7702|7742) [[ "$total_cpus" -ge '24' ]] && echo "24" || echo "0" ;;
      7H12|7F52|7F72) [[ "$total_cpus" -ge '16' ]] && echo "16" || echo "0" ;;
      # Milan (3rd Gen)
      7313) [[ "$total_cpus" -ge '8' ]] && echo "8" || echo "0" ;;
      7413|7443) [[ "$total_cpus" -ge '12' ]] && echo "12" || echo "0" ;;
      7453) [[ "$total_cpus" -ge '14' ]] && echo "14" || echo "0" ;;
      7513|7543|7643|7663|73F3) [[ "$total_cpus" -ge '16' ]] && echo "16" || echo "0" ;;
      7713|7763|75F3) [[ "$total_cpus" -ge '32' ]] && echo "32" || echo "0" ;;
      74F3) [[ "$total_cpus" -ge '24' ]] && echo "24" || echo "0" ;;
      # Milan-X (3rd Gen - 3D V-Cache)
      7373X) [[ "$total_cpus" -ge '16' ]] && echo "16" || echo "0" ;;
      7473X) [[ "$total_cpus" -ge '24' ]] && echo "24" || echo "0" ;;
      7573X) [[ "$total_cpus" -ge '32' ]] && echo "32" || echo "0" ;;
      7773X) [[ "$total_cpus" -ge '64' ]] && echo "64" || echo "0" ;;
      # Genoa (4th Gen)
      9124|9174F) [[ "$total_cpus" -ge '16' ]] && echo "16" || echo "0" ;;
      9224|9254|9274F) [[ "$total_cpus" -ge '24' ]] && echo "24" || echo "0" ;;
      9334|9354|9374F) [[ "$total_cpus" -ge '32' ]] && echo "32" || echo "0" ;;
      9454|9474F) [[ "$total_cpus" -ge '48' ]] && echo "48" || echo "0" ;;
      9534|9554|9554P) [[ "$total_cpus" -ge '64' ]] && echo "64" || echo "0" ;;
      9634) [[ "$total_cpus" -ge '84' ]] && echo "84" || echo "0" ;;
      9654|9654P) [[ "$total_cpus" -ge '96' ]] && echo "96" || echo "0" ;;
      # Bergamo (4th Gen - Cloud Optimized)
      9754|9734|9684|9664) [[ "$total_cpus" -ge '96' ]] && echo "96" || echo "0" ;;
      # Siena (4th Gen - Edge Optimized)
      8004) [[ "$total_cpus" -ge '8' ]] && echo "8" || echo "0" ;;
      8024) [[ "$total_cpus" -ge '16' ]] && echo "16" || echo "0" ;;
      8124|8224) [[ "$total_cpus" -ge '24' ]] && echo "24" || echo "0" ;;
      8324|8434) [[ "$total_cpus" -ge '32' ]] && echo "32" || echo "0" ;;
      8534) [[ "$total_cpus" -ge '48' ]] && echo "48" || echo "0" ;;
      *) echo "0" ;;
    esac
  else
    echo "0"
  fi
}

# Optimized CPU detection for compilation thread optimization
CPUS=$(grep -c "processor" /proc/cpuinfo)
EPYC_OPTIMAL=$(detect_amd_epyc_cpus)

# Apply EPYC-specific optimization if detected, otherwise use standard logic
if [[ "$CPUS" -gt '8' ]]; then
    if [[ "$EPYC_OPTIMAL" -gt '0' ]]; then
        # AMD EPYC detected - use optimal thread count for maximum boost clock
        CPUS=$EPYC_OPTIMAL
    fi
    # Note: Non-EPYC systems with >8 cores keep detected CPUS value
fi

# Set make threads for parallel compilation
MAKETHREADS=" -j$CPUS"
if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
  AXEL_VER='2.16.1'
  AXEL_LINKFILE="axel-${AXEL_VER}.tar.gz"
  AXEL_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/axel/v${AXEL_VER}.tar.gz"
  AXEL_LINKLOCAL="https://github.com/axel-download-accelerator/axel/archive/v${AXEL_VER}.tar.gz"

fi

if [ -f /etc/centminmod/custom_config.inc ]; then
  source /etc/centminmod/custom_config.inc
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
  elif [[ "$CENTOS_TEN" = '10' ]] && [ ! "$(grep -w 'exclude' /etc/yum.conf)" ]; then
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

# some centos images don't even install tar by default !
if [[ "$CENTOS_TEN" -eq '10' && ! -f /usr/bin/tar ]]; then
  yum -y -q install tar
elif [[ "$CENTOS_NINE" -eq '9' && ! -f /usr/bin/tar ]]; then
  yum -y -q install tar
elif [[ "$CENTOS_EIGHT" -eq '8' && ! -f /usr/bin/tar ]]; then
  yum -y -q install tar
elif [[ "$CENTOS_SEVEN" -eq '7' && ! -f /usr/bin/tar ]]; then
  yum -y -q install tar
elif [[ "$CENTOS_SIX" -eq '6' && ! -f /bin/tar ]]; then
  yum -y -q install tar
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

#########################################################
# EL10 BATCH OPTIMIZATION: Group 4B - System Management Tools
# Batch install system tools: sysstat, chrony, procps-ng
# Reduces individual DNF calls for system management packages
# Estimated time savings: 15-25 seconds
#########################################################
install_group4_system_tools_batch() {
  if [[ "$CENTOS_TEN" -eq '10' ]] && [[ "$CENTOS_TEN_BATCH_INSTALL" = [yY] ]]; then
    echo "*************************************************"
    echo "* Installing EL10 system management tools (batch)"
    echo "*************************************************"

    local missing_pkgs=""
    local batch_start=$(date +%s)

    # Check which packages need installation
    [[ ! -f /usr/bin/sar ]] && missing_pkgs+=" sysstat"

    # Check chrony only if not in OpenVZ/LXD
    if [[ ! -f /.dockerenv ]] && [[ ! -f /proc/user_beancounters ]] && [[ "$CHECK_LXD" != [yY] ]]; then
      if ! rpm -q chrony >/dev/null 2>&1; then
        missing_pkgs+=" chrony"
      fi
    fi

    # Check procps-ng for sysctl
    if [[ ! -d /etc/sysctl.d || ! -f /usr/sbin/sysctl ]]; then
      missing_pkgs+=" procps-ng"
    fi

    if [[ -n "$missing_pkgs" ]]; then
      echo "----------------------------------------------------------------------------------"
      echo "Installing: ${missing_pkgs}"
      echo "----------------------------------------------------------------------------------"
      time $YUMDNFBIN -y -q install${missing_pkgs}${DISABLEREPO_DNF}

      local batch_end=$(date +%s)
      local batch_duration=$((batch_end - batch_start))
      echo "----------------------------------------------------------------------------------"
      echo "* Group 4B batch completed (${batch_duration}s)"
      echo "----------------------------------------------------------------------------------"
      GROUP4B_INSTALLED='y'
    else
      echo "* All Group 4B packages already installed"
      GROUP4B_INSTALLED='y'
    fi
    echo "*************************************************"
  fi
}

# Execute Group 4B batch installation
install_group4_system_tools_batch

if [[ "$GROUP4B_INSTALLED" != 'y' ]] && [ ! -f /usr/bin/sar ]; then
  time $YUMDNFBIN -y -q install sysstat${DISABLEREPO_DNF}
  if [[ "$(uname -m)" = 'x86_64' || "$(uname -m)" = 'aarch64' ]]; then
    SARCALL='/usr/lib64/sa/sa1'
  else
    SARCALL='/usr/lib/sa/sa1'
  fi
  if [[ "$CENTOS_SIX" = '6' ]]; then
    sed -i 's|10|5|g' /etc/cron.d/sysstat
    if [ -d /etc/cron.d ]; then
      echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
    fi
    service sysstat restart
    chkconfig sysstat on
  elif [[ "$CENTOS_SEVEN" = '7' ]]; then
    sed -i 's|10|5|g' /etc/cron.d/sysstat
    if [ -d /etc/cron.d ]; then
      echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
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
    if [ -d /etc/cron.d ]; then
      echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
    fi
    service sysstat restart
    chkconfig sysstat on
  elif [[ "$CENTOS_SEVEN" = '7' ]]; then
    sed -i 's|10|5|g' /etc/cron.d/sysstat
    if [ -d /etc/cron.d ]; then
      echo '* * * * * root /usr/lib64/sa/sa1 1 1' > /etc/cron.d/cmsar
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

if [ -f /proc/user_beancounters ]; then
    echo "OpenVZ system detected, NTP not installed"
elif [[ "$CHECK_LXD" = [yY] ]]; then
    echo "LXC/LXD container system detected, NTP not installed"
else
  if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
      echo
      echo "*************************************************"
      echo "* Installing chronyd and syncing time"
      echo "*************************************************"
      if [[ "$GROUP4B_INSTALLED" != 'y' ]]; then
        time $YUMDNFBIN -y install chrony
      fi
      systemctl start chronyd
      systemctl enable chronyd
      systemctl status chronyd --no-pager
      echo "current chrony ntp servers"
      chronyc sources
  else
    if [ ! -f /usr/sbin/ntpd ]; then
      echo "*************************************************"
      echo "* Installing NTP and syncing time"
      echo "*************************************************"
      echo "The date/time before was:"
      date
      echo
      time $YUMDNFBIN -y install ntp
      chkconfig ntpd on
      if [ -f /etc/ntp.conf ]; then
        if [[ -z "$(grep 'logfile' /etc/ntp.conf)" ]]; then
            echo "logfile /var/log/ntpd.log" >> /etc/ntp.conf
            ls -lahrt /var/log | grep 'ntpd.log'
        fi
        echo "current ntp servers"
        NTPSERVERS=$(awk '/server / {print $2}' /etc/ntp.conf | grep ntp.org | sort -r)
        for s in $NTPSERVERS; do
          if [ -f /usr/bin/nc ]; then
            echo -ne "\n$s test connectivity: "
            if [[ "$(echo | nc -u -w1 $s 53 >/dev/null 2>&1 ;echo $?)" = '0' ]]; then
            echo " ok"
            else
            echo " error"
            fi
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
    fi
  fi
  echo "The date/time is now:"
  date
fi

# only run for CentOS 6.x
if [[ "$CENTOS_SIX" = '6' ]]; then
    echo ""
    echo "Check for existing mysql-server packages"
    OLDMYSQLSERVER=`rpm -qa | grep 'mysql-server' | head -n1`
    if [[ ! -z "$OLDMYSQLSERVER" ]]; then
        echo "rpm -e --nodeps $OLDMYSQLSERVER"
        rpm -e --nodeps $OLDMYSQLSERVER
    fi
fi # CENTOS_SEVEN != 7

# only run for CentOS 7.x
if [[ "$CENTOS_SEVEN" = '7' ]]; then
    echo ""
    echo "Check for existing mariadb packages"
    OLDMYSQLSERVER=`rpm -qa | grep 'mariadb-server' | head -n1`
    if [[ ! -z "$OLDMYSQLSERVER" ]]; then
        echo "rpm -e --nodeps $OLDMYSQLSERVER"
        rpm -e --nodeps $OLDMYSQLSERVER
    fi
    echo ""
    echo "Check for existing mariadb-libs package"
    OLDMYSQL_LIBS=`rpm -qa | grep 'mariadb-libs' | head -n1`
    if [[ ! -z "$OLDMYSQL_LIBS" ]]; then
        # echo "rpm -e --nodeps $OLDMYSQL_LIBS"
        # rpm -e --nodeps $OLDMYSQL_LIBS
        echo "yum -y remove mariadb-libs"
        yum -y remove mariadb-libs
    fi
    echo ""
    # Should not exist on CentOS 7 systems
    echo "Check for existing MySQL-shared-compat"
    OLDMYSQL_SHAREDCOMPAT=`rpm -qa | grep 'MySQL-shared-compat' | head -n1`
    if [[ ! -z "$OLDMYSQL_SHAREDCOMPAT" ]]; then
        echo "yum -y remove MySQL-shared-compat"
        yum -y remove MySQL-shared-compat
    fi
fi # CENTOS_SEVEN != 7

sar_call() {
  # M10: guard against $SARCALL being unset or non-executable. If
  # sysstat install was skipped (very minimal images / containers),
  # bash would expand "$SARCALL 1 1" to " 1 1" and try to execute
  # the command "1", emitting `bash: 1: command not found` at every
  # call site.
  [[ -x "$SARCALL" ]] && "$SARCALL" 1 1 || true
}

double_check_wget_bc() {
  if [ ! -f /usr/bin/wget ]; then
    yum -y -q install wget
  fi
  if [ ! -f /usr/bin/bc ]; then
    yum -y -q install bc
  fi
  if [ ! -f /usr/bin/nano ]; then
    yum -y -q install nano
  fi
}

systemstats() {
  if [ -d /root/centminlogs ]; then
    sar -u > /root/centminlogs/sar-u-installstats.log
    sar -q > /root/centminlogs/sar-q-installstats.log
    sar -r > /root/centminlogs/sar-r-installstats.log
    if [ ! -f /proc/user_beancounters ]; then
    sar -d > /root/centminlogs/sar-d-installstats.log
    fi
    sar -b > /root/centminlogs/sar-b-installstats.log
    if [[ "$(hostname -f 2>&1 | grep -w 'Unknown host')" || "$(hostname -f 2>&1 | grep -w 'service not known')" ]]; then
      SERVERHOSTNAME=$(hostname)
    else
      SERVERHOSTNAME=$(hostname -f)
    fi
    sed -i "s|$SERVERHOSTNAME|hostname|" /root/centminlogs/sar-u-installstats.log
    sed -i "s|$SERVERHOSTNAME|hostname|" /root/centminlogs/sar-q-installstats.log
    sed -i "s|$SERVERHOSTNAME|hostname|" /root/centminlogs/sar-r-installstats.log
    if [ ! -f /proc/user_beancounters ]; then
    sed -i "s|$SERVERHOSTNAME|hostname|" /root/centminlogs/sar-d-installstats.log
    fi
    sed -i "s|$SERVERHOSTNAME|hostname|" /root/centminlogs/sar-b-installstats.log
    if [[ "$CENTOS_SEVEN" = '7' ]]; then
      if [[ "$(uname -m)" = 'x86_64' ]]; then
        if [ -f /var/cache/yum/x86_64/7/timedhosts.txt ]; then
          sort -k2 /var/cache/yum/x86_64/7/timedhosts.txt > /root/centminlogs/yum-timedhosts.txt
        fi
      fi
    else
      if [[ "$(uname -m)" = 'x86_64' ]]; then
        if [ -f /var/cache/yum/timedhosts.txt ]; then
          sort -k2 /var/cache/yum/timedhosts.txt > /root/centminlogs/yum-timedhosts.txt
        fi
      else
        if [ -f /var/cache/yum/i386/6/timedhosts.txt ]; then
          sort -k2 /var/cache/yum/i386/6/timedhosts.txt > /root/centminlogs/yum-timedhosts.txt
        fi
      fi
    fi
  fi
  if [ -f /etc/cron.d/cmsar ]; then
    rm -rf /etc/cron.d/cmsar
  fi
}

scl_install() {
  # if gcc version is less than 4.7 (407) install scl collection yum repo
  if [[ "$CENTOS_SIX" = '6' ]]; then
    # if devtoolset exists, enable it first before checking gcc versions
    if [[ "$DEVTOOLSETSIX" = [yY] ]]; then
      if [[ -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-6/enable
      fi
    else
      if [[ -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        source /opt/rh/devtoolset-6/enable
      fi
    fi
    if [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -lt '407' ]]; then
      echo "install centos-release-scl for newer gcc and g++ versions"
      if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
        if [[ "$(rpm -ql centos-release-scl >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
          time $YUMDNFBIN -y -q install centos-release-scl
        fi
        sar_call
      else
        if [[ "$(rpm -ql centos-release-scl >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
          time $YUMDNFBIN -y -q install centos-release-scl --disablerepo=rpmforge
        fi
        sar_call
      fi
      if [[ "$DEVTOOLSETSIX" = [yY] ]]; then
        if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils
          sar_call
        else
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils --disablerepo=rpmforge
          sar_call
        fi
        echo
        /opt/rh/devtoolset-6/root/usr/bin/gcc --version
        /opt/rh/devtoolset-6/root/usr/bin/g++ --version
      else
        if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils
          sar_call
        else
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils --disablerepo=rpmforge
          sar_call
        fi
        echo
        /opt/rh/devtoolset-6/root/usr/bin/gcc --version
        /opt/rh/devtoolset-6/root/usr/bin/g++ --version
      fi
    fi
  elif [[ "$CENTOS_SEVEN" = '7' ]]; then
      if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
        if [[ "$(rpm -ql centos-release-scl >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
          time $YUMDNFBIN -y -q install centos-release-scl
        fi
        sar_call
      else
        if [[ "$(rpm -ql centos-release-scl >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
          time $YUMDNFBIN -y -q install centos-release-scl --disablerepo=rpmforge
        fi
        sar_call
      fi
      if [[ "$DEVTOOLSETNINE" = [yY] ]]; then
        if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
          time $YUMDNFBIN -y -q install devtoolset-9-gcc devtoolset-9-gcc-c++ devtoolset-9-binutils
          time $YUMDNFBIN -y -q install devtoolset-8-gcc devtoolset-8-gcc-c++ devtoolset-8-binutils
          time $YUMDNFBIN -y -q install devtoolset-7-gcc devtoolset-7-gcc-c++ devtoolset-7-binutils
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils
          sar_call
        else
          time $YUMDNFBIN -y -q install devtoolset-9-gcc devtoolset-9-gcc-c++ devtoolset-9-binutils --disablerepo=rpmforge
          time $YUMDNFBIN -y -q install devtoolset-8-gcc devtoolset-8-gcc-c++ devtoolset-8-binutils --disablerepo=rpmforge
          time $YUMDNFBIN -y -q install devtoolset-7-gcc devtoolset-7-gcc-c++ devtoolset-7-binutils --disablerepo=rpmforge
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils --disablerepo=rpmforge
          sar_call
        fi
        echo
        /opt/rh/devtoolset-9/root/usr/bin/gcc --version
        /opt/rh/devtoolset-9/root/usr/bin/g++ --version
      elif [[ "$DEVTOOLSETEIGHT" = [yY] ]]; then
        if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
          time $YUMDNFBIN -y -q install devtoolset-8-gcc devtoolset-8-gcc-c++ devtoolset-8-binutils
          time $YUMDNFBIN -y -q install devtoolset-7-gcc devtoolset-7-gcc-c++ devtoolset-7-binutils
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils
          sar_call
        else
          time $YUMDNFBIN -y -q install devtoolset-8-gcc devtoolset-8-gcc-c++ devtoolset-8-binutils --disablerepo=rpmforge
          time $YUMDNFBIN -y -q install devtoolset-7-gcc devtoolset-7-gcc-c++ devtoolset-7-binutils --disablerepo=rpmforge
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils --disablerepo=rpmforge
          sar_call
        fi
        echo
        /opt/rh/devtoolset-8/root/usr/bin/gcc --version
        /opt/rh/devtoolset-8/root/usr/bin/g++ --version
      elif [[ "$DEVTOOLSETSEVEN" = [yY] ]]; then
        if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
          time $YUMDNFBIN -y -q install devtoolset-7-gcc devtoolset-7-gcc-c++ devtoolset-7-binutils
          sar_call
        else
          time $YUMDNFBIN -y -q install devtoolset-7-gcc devtoolset-7-gcc-c++ devtoolset-7-binutils --disablerepo=rpmforge
          sar_call
        fi
        echo
        /opt/rh/devtoolset-7/root/usr/bin/gcc --version
        /opt/rh/devtoolset-7/root/usr/bin/g++ --version
      elif [[ "$DEVTOOLSETSIX" = [yY] ]]; then
        if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils
          sar_call
        else
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils --disablerepo=rpmforge
          sar_call
        fi
        echo
        /opt/rh/devtoolset-6/root/usr/bin/gcc --version
        /opt/rh/devtoolset-6/root/usr/bin/g++ --version
      else
        if [[ -z "$(rpm -qa | grep rpmforge)" ]]; then
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils
          sar_call
        else
          time $YUMDNFBIN -y -q install devtoolset-6-gcc devtoolset-6-gcc-c++ devtoolset-6-binutils --disablerepo=rpmforge
          sar_call
        fi
        echo
        /opt/rh/devtoolset-6/root/usr/bin/gcc --version
        /opt/rh/devtoolset-6/root/usr/bin/g++ --version
      fi
  fi # centos 6 only needed
}

gccdevtools() {
  if [[ ! -f /opt/rh/devtoolset-4/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-4/root/usr/bin/g++ || ! -f /opt/rh/devtoolset-6/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]] && [[ "$CENTOS_SIX" = '6' ]]; then
    scl_install
    unset CC
    unset CXX
    if [[ "$DEVTOOLSETSIX" = [yY] ]]; then
      export CC="/opt/rh/devtoolset-6/root/usr/bin/gcc"
      export CXX="/opt/rh/devtoolset-6/root/usr/bin/g++" 
    else
      export CC="/opt/rh/devtoolset-6/root/usr/bin/gcc"
      export CXX="/opt/rh/devtoolset-6/root/usr/bin/g++" 
    fi
  elif [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -lt '407' ]]; then
    unset CC
    unset CXX
    export CC="/opt/rh/devtoolset-6/root/usr/bin/gcc"
    export CXX="/opt/rh/devtoolset-6/root/usr/bin/g++" 
  elif [[ -f /opt/rh/devtoolset-4/root/usr/bin/gcc && -f /opt/rh/devtoolset-4/root/usr/bin/g++ ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1,2 | sed "s|\.|0|")" -lt '407' ]]; then
    unset CC
    unset CXX
    export CC="/opt/rh/devtoolset-4/root/usr/bin/gcc"
    export CXX="/opt/rh/devtoolset-4/root/usr/bin/g++" 
  fi
}

el6_devtoolset() {
  # CentOS 6 system GCC 4.4.7 rejects current build flags (-fstack-protector-strong), so the
  # installer's own builds and centmin.sh's fail with "C compiler cannot create executables".
  # Install devtoolset-9, the newest the CentOS 6.10 SCLo repo has, and put it first in PATH;
  # centmin.sh's CentOS 6 devtoolset routine then uses it too. Needs working SCLo repos.
  if [[ "$CENTOS_SIX" != '6' ]]; then
    return 0
  fi
  if [[ ! -x /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -x /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
    if ! rpm -q centos-release-scl >/dev/null 2>&1; then
      time $YUMDNFBIN -y -q install centos-release-scl
    fi
    time $YUMDNFBIN -y -q install devtoolset-9-gcc devtoolset-9-gcc-c++ devtoolset-9-binutils
  fi
  if [[ -x /opt/rh/devtoolset-9/root/usr/bin/gcc && -x /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
    export PATH="/opt/rh/devtoolset-9/root/usr/bin:$PATH"
    echo "CentOS 6: using $(gcc --version | head -n1)"
  else
    echo "WARNING: devtoolset-9 install failed: CentOS 6 source builds need the CentOS SCLo repos"
  fi
}

source_pcreinstall() {
  if [[ "$(/usr/local/bin/pcre-config --version 2>&1 | grep -q ${ALTPCRE_VERSION} >/dev/null 2>&1; echo $?)" != '0' ]]; then
  cd "$DIR_TMP"
  cecho "Download $ALTPCRELINKFILE ..." $boldyellow
  if [ -s "$ALTPCRELINKFILE" ]; then
    cecho "$ALTPCRELINKFILE Archive found, skipping download..." $boldgreen
  else
    wget --progress=bar "$ALTPCRELINK" --tries=3 
    ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
      cecho "Error: $ALTPCRELINKFILE download failed." $boldgreen
      exit #$ERROR
    else 
      cecho "Download done." $boldyellow
    fi
  fi
  
  tar xzf "$ALTPCRELINKFILE"
  ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
    cecho "Error: $ALTPCRELINKFILE extraction failed." $boldgreen
    exit #$ERROR
  else 
    cecho "$ALTPCRELINKFILE valid file." $boldyellow
    echo ""
  fi
  cd "pcre-${ALTPCRE_VERSION}"
  CFLAGS="-fPIC -O2 -fstack-protector-strong -D_FORTIFY_SOURCE=2" CPPFLAGS="-D_FORTIFY_SOURCE=2" CXXFLAGS="-fPIC -O2" LDFLAGS="-Wl,-z,relro,-z,now -pie" ./configure --enable-utf8 --enable-unicode-properties --enable-pcre16 --enable-pcre32 --enable-pcregrep-libz --enable-pcregrep-libbz2 --enable-pcretest-libreadline --enable-jit
  sar_call
  make${MAKETHREADS}
  sar_call
  make install
  sar_call
  /usr/local/bin/pcre-config --version
  fi
}

source_wgetinstall() {
  if [[ "$(/usr/local/bin/wget -V | head -n1 | awk '{print $3}' | grep -q ${WGET_VERSION} >/dev/null 2>&1; echo $?)" != '0' ]]; then
  cd "$DIR_TMP"
  cecho "Download $WGET_FILENAME ..." $boldyellow
  if [ -s "$WGET_FILENAME" ]; then
    cecho "$WGET_FILENAME Archive found, skipping download..." $boldgreen
  else
    wget --progress=bar "$WGET_LINK" -O "$WGET_FILENAME" --tries=3 
    ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
      cecho "Error: $WGET_FILENAME download failed." $boldgreen
      exit #$ERROR
    else 
      cecho "Download done." $boldyellow
    fi
  fi
  
  tar xzf "$WGET_FILENAME"
  ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
    cecho "Error: $WGET_FILENAME extraction failed." $boldgreen
    exit #$ERROR
  else 
    cecho "$WGET_FILENAME valid file." $boldyellow
    echo ""
  fi
  cd "wget-${WGET_VERSION}"
  if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
    gccdevtools
  fi
  make clean
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    export CFLAGS="-O2 -g -pipe -Wall -Wp,-D_FORTIFY_SOURCE=2 -fexceptions -fstack-protector-strong --param=ssp-buffer-size=4 -grecord-gcc-switches -m64 -mtune=generic"
    export PCRE_CFLAGS="-I /usr/local/include"
    export PCRE_LIBS="-L /usr/local/lib -lpcre"
    # ensure wget.sh installer utilises system openssl
    export OPENSSL_CFLAGS="-I /usr/include"
    export OPENSSL_LIBS="-L /usr/lib64 -lssl -lcrypto"
  else
    export CFLAGS="-O2 -g -pipe -Wall -Wp,-D_FORTIFY_SOURCE=2 -fexceptions -fstack-protector-strong --param=ssp-buffer-size=4 -grecord-gcc-switches -mtune=generic"
    export PCRE_CFLAGS="-I /usr/local/include"
    export PCRE_LIBS="-L /usr/local/lib -lpcre"
    if [[ "$CENTOS_TEN" -eq '10' ]]; then
      CACERT_BUNDLE_PATH='ca_certificate=/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem'
    else
      CACERT_BUNDLE_PATH='ca_certificate=/etc/pki/tls/certs/ca-bundle.crt'
    fi
    if [ -f /root/.wgetrc ]; then
      \cp -fp /root/.wgetrc /root/.wgetrc-bak
      echo "$CACERT_BUNDLE_PATH" > /root/.wgetrc
    else
      echo "$CACERT_BUNDLE_PATH" > /root/.wgetrc
    fi
  fi
  # ./configure --with-ssl=openssl PCRE_CFLAGS="-I /usr/local/include" PCRE_LIBS="-L /usr/local/lib -lpcre"
  ./configure --with-ssl=openssl
  sar_call
  make${MAKETHREADS}
  sar_call
  make install
  sar_call
  echo "/usr/local/lib/" > /etc/ld.so.conf.d/wget.conf
  ldconfig
  if [[ ! "$(grep '^alias wget' /root/.bashrc)" ]]; then
    echo "alias wget='/usr/local/bin/wget'" >> /root/.bashrc
  fi
  . /root/.bashrc
  if [[ "$(id -u)" -ne '0' ]]; then
    if [[ ! "$(grep '^alias wget' $HOME/.bashrc)" ]]; then
      echo -e "\nalias wget='/usr/local/bin/wget'" >> $HOME/.bashrc
    fi
    . $HOME/.bashrc
  fi

  echo
  cecho "--------------------------------------------------------" $boldgreen
  echo "ldconfig -p | grep libpcre.so.1"
  ldconfig -p | grep libpcre.so.1
  echo
  echo "ldd $(which wget)"
  ldd $(which wget)
  cecho "--------------------------------------------------------" $boldgreen
  cecho "wget -V" $boldyellow
  wget -V
  cecho "--------------------------------------------------------" $boldgreen
  cecho "wget ${WGET_VERSION} installed at /usr/local/bin/wget" $boldyellow
  cecho "--------------------------------------------------------" $boldgreen
  if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
    unset CFLAGS
  fi
  echo
  fi
}

fileperm_fixes() {
  if [ -f /usr/lib/udev/rules.d/60-net.rules ]; then
    if [[ "$(lsattr /usr/lib/udev/rules.d/60-net.rules | cut -c5)" = 'i' ]]; then
      # fix for some centos 7 vps templates on vps hosts setting chattr +i on
      # /usr/lib/udev/rules.d/60-net.rules preventing yum updates for initscripts
      # yum packages
      chattr -i /usr/lib/udev/rules.d/60-net.rules
    fi
  fi
}

libc_fix() {
  # https://community.centminmod.com/posts/52555/
  # H1: install the DNF4 versionlock plugin first (was previously commented
  # out — bare `yum versionlock` silently no-op'd via 2>/dev/null when the
  # plugin was not on disk yet). The earlier stricter branches that gated on
  # `! -f /etc/yum/pluginconf.d/versionlock.conf` were unreachable on EL8/9/10
  # because that file ships with dnf-plugins-core, and were also shadowed by
  # the unconditional CENTOS_TEN/NINE/EIGHT cascade above. Removed.
  # EL8/EL9/EL10: no version lock here. tools/php-libs-versionlock.sh locks
  # libc-client and uw-imap-devel at the end of the install once the PHP imap
  # extension links them, and centmin.sh menu 5 updates them. The EL8/EL9
  # `dnf versionlock add` this replaced kept menu 5 from ever updating them.
  if [[ "$CENTOS_TEN" -eq '10' ]]; then
    # EL10 libc-client/uw-imap-devel only exist in Remi, which is not installed
    # yet: remitenyum installs them. Installing them here failed the whole
    # transaction, plugin included.
    yum -y install python3-dnf-plugin-versionlock
  elif [[ "$CENTOS_NINE" -eq '9' || "$CENTOS_EIGHT" -eq '8' ]]; then
    yum -y install python3-dnf-plugin-versionlock libc-client uw-imap-devel
  elif [[ "$CENTOS_SEVEN" -eq '7' && ! -f /etc/yum/pluginconf.d/versionlock.conf && "$(rpm -qa libc-client)" = 'libc-client-2007f-16.el7.x86_64' ]]; then
    yum -y install yum-plugin-versionlock uw-imap-devel
    yum versionlock libc-client uw-imap-devel
  elif [[ "$CENTOS_SEVEN" -eq '7' && ! -f /etc/yum/pluginconf.d/versionlock.conf && "$(rpm -qa libc-client)" != 'libc-client-2007f-16.el7.x86_64' ]]; then
    INIT_DIR=$(echo $PWD)
    cd /svr-setup
    wget ${LOCALCENTMINMOD_MIRROR}/centminmodparts/uw-imap/libc-client-2007f-16.el7.x86_64.rpm
    wget ${LOCALCENTMINMOD_MIRROR}/centminmodparts/uw-imap/uw-imap-devel-2007f-16.el7.x86_64.rpm
    yum -y remove libc-client
    yum -y localinstall libc-client-2007f-16.el7.x86_64.rpm uw-imap-devel-2007f-16.el7.x86_64.rpm
    yum -y install yum-plugin-versionlock
    yum versionlock libc-client uw-imap-devel uw-imap-devel
    cd "$INIT_DIR"
   elif [[ "$CENTOS_SEVEN" -eq '7' && -f /etc/yum/pluginconf.d/versionlock.conf && "$(rpm -qa libc-client)" != 'libc-client-2007f-16.el7.x86_64' ]]; then
    INIT_DIR=$(echo $PWD)
    cd /svr-setup
    wget ${LOCALCENTMINMOD_MIRROR}/centminmodparts/uw-imap/libc-client-2007f-16.el7.x86_64.rpm
    wget ${LOCALCENTMINMOD_MIRROR}/centminmodparts/uw-imap/uw-imap-devel-2007f-16.el7.x86_64.rpm
    yum versionlock delete libc-client uw-imap-devel
    yum -y remove libc-client
    yum -y localinstall libc-client-2007f-16.el7.x86_64.rpm uw-imap-devel-2007f-16.el7.x86_64.rpm
    yum versionlock libc-client uw-imap-devel uw-imap-devel
    cd "$INIT_DIR" 
  fi
}

skip_broken_report() {
  # M8: emit a notice surfacing packages silently dropped by --skip-broken
  # in the most recent DNF transaction. --skip-broken is kept (it is
  # load-bearing across EL8/9/10 phase 1-4 batches) but its previously-
  # invisible skips are now logged. Non-fatal: returns success even if
  # inspection fails so the install flow is not interrupted.
  local label="${1:-batch}"
  if [ -x /usr/bin/dnf ]; then
    local skipped
    skipped=$(dnf history info last 2>/dev/null \
      | awk '/^[[:space:]]*(Skipped|Failed|Aborted)/ {print}' \
      | head -5)
    if [ -n "$skipped" ]; then
      echo "[--skip-broken] (${label}) DNF reported the following:"
      printf '  %s\n' "$skipped"
    fi
    # package arguments that never resolve are not in dnf history, but dnf
    # logs them to /var/log/dnf.log: report those logged since the last call
    if [ -f /var/log/dnf.log ]; then
      local dnflog_lines nomatch
      dnflog_lines=$(wc -l < /var/log/dnf.log)
      # dnf.log rotated since the last call
      if [[ "${SKIP_BROKEN_DNFLOG_LINE:-0}" -gt "$dnflog_lines" ]]; then
        SKIP_BROKEN_DNFLOG_LINE=0
      fi
      nomatch=$(tail -n +$(( ${SKIP_BROKEN_DNFLOG_LINE:-0} + 1 )) /var/log/dnf.log \
        | sed 's/\x1b\[[0-9;]*m//g' \
        | awk -F'No match for argument: ' 'NF > 1 {print $2}' \
        | sort -u | tr '\n' ' ')
      SKIP_BROKEN_DNFLOG_LINE="$dnflog_lines"
      if [ -n "$nomatch" ]; then
        echo "[--skip-broken] (${label}) packages not found: ${nomatch}"
      fi
    fi
  fi
  return 0
}

opt_tcp() {
#######################################################
# check if custom open file descriptor limits already exist
    LIMITSCONFCHECK=`grep '* hard nofile 524288' /etc/security/limits.conf`
    if [[ -z $LIMITSCONFCHECK ]]; then
        # Set VPS hard/soft limits
        echo "* soft nofile 524288" >>/etc/security/limits.conf
        echo "* hard nofile 524288" >>/etc/security/limits.conf
# https://community.centminmod.com/posts/52406/
if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [ ! -f /etc/rc.d/rc.local ]; then


cat > /usr/lib/systemd/system/rc-local.service <<EOF
# This unit gets pulled automatically into multi-user.target by
# systemd-rc-local-generator if /etc/rc.d/rc.local is executable.
[Unit]
Description=/etc/rc.d/rc.local Compatibility
ConditionFileIsExecutable=/etc/rc.d/rc.local
After=network.target

[Service]
Type=forking
ExecStart=/etc/rc.d/rc.local start
TimeoutSec=0
RemainAfterExit=yes
EOF

cat > /etc/rc.d/rc.local <<EOF
#!/bin/bash
# THIS FILE IS ADDED FOR COMPATIBILITY PURPOSES
#
# It is highly advisable to create own systemd services or udev rules
# to run scripts during boot instead of using this file.
#
# In contrast to previous versions due to parallel execution during boot
# this script will NOT be run after all other services.
#
# Please note that you must run 'chmod +x /etc/rc.d/rc.local' to ensure
# that this script will be executed during boot.

touch /var/lock/subsys/local
EOF

# remove non-standard centos 7 service file if detected
if [ -f /etc/systemd/system/rc-local.service ]; then
  echo "cat /etc/systemd/system/rc-local.service"
  cat /etc/systemd/system/rc-local.service
  echo
  rm -rf /etc/systemd/system/rc-local.service
  rm -rf /var/lock/subsys/local
  systemctl daemon-reload
  systemctl stop rc-local.service
fi

  chmod +x /etc/rc.d/rc.local
  pushd /etc; ln -s rc.d/rc.local /etc/rc.local; popd
  systemctl daemon-reload
  systemctl start rc-local.service
  systemctl status rc-local.service --no-pager
fi
        ulimit -n 524288
        # L7: grep-guard the rc.local append so re-runs do not accumulate
        # duplicate `ulimit -n 524288` lines (mirrors the adjacent guarded
        # /var/run/php-fpm append below).
        if [[ ! "$(grep '^ulimit -n 524288' /etc/rc.local)" ]]; then
          echo "ulimit -n 524288" >> /etc/rc.local
        fi
        if [[ ! "$(grep '/var/run/php-fpm' /etc/rc.local)" ]]; then
          echo 'if [ ! -d /var/run/php-fpm/ ]; then mkdir -p /var/run/php-fpm/; fi' >> /etc/rc.local
        fi
    fi # check if custom open file descriptor limits already exist

    if [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
        # centos 8
        if [[ -f /etc/security/limits.d/20-nproc.conf ]]; then
cat > "/etc/security/limits.d/20-nproc.conf" <<EOF
# Default limit for number of user's processes to prevent
# accidental fork bombs.
# See rhbz #432903 for reasoning.

*          soft    nproc     8192
*          hard    nproc     8192
nginx      soft    nproc     32278
nginx      hard    nproc     32278
root       soft    nproc     unlimited
EOF
      fi
    elif [[ "$CENTOS_SEVEN" = '7' ]]; then
        # centos 7
        if [[ -f /etc/security/limits.d/20-nproc.conf ]]; then
cat > "/etc/security/limits.d/20-nproc.conf" <<EOF
# Default limit for number of user's processes to prevent
# accidental fork bombs.
# See rhbz #432903 for reasoning.

*          soft    nproc     8192
*          hard    nproc     8192
nginx      soft    nproc     32278
nginx      hard    nproc     32278
root       soft    nproc     unlimited
EOF
      fi
    else
        # centos 6
        if [[ -f /etc/security/limits.d/90-nproc.conf ]]; then
cat > "/etc/security/limits.d/90-nproc.conf" <<EOF
# Default limit for number of user's processes to prevent
# accidental fork bombs.
# See rhbz #432903 for reasoning.

*          soft    nproc     8192
*          hard    nproc     8192
nginx      soft    nproc     32278
nginx      hard    nproc     32278
root       soft    nproc     unlimited
EOF
        fi # raise user process limits
    fi

if [[ ! -f /proc/user_beancounters ]]; then
    if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
        TCPMEMTOTAL=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
        if [ "$TCPMEMTOTAL" -le '3000000' ]; then
          TCP_OPTMEM_MAX='8192'
        else
          TCP_OPTMEM_MAX='81920'
        fi
        if [[ "$CENTOS_TEN" = '10' ]]; then
          TCP_PID_MAX='4194300'
          TCP_BACKLOG='524280'
        elif [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' ]]; then
          TCP_PID_MAX='4194300'
          TCP_BACKLOG='524280'
        elif [[ "$CENTOS_SEVEN" = '7' ]]; then
          TCP_PID_MAX='65535'
          TCP_BACKLOG='65535'
        fi
        if [[ ! -d /etc/sysctl.d || ! -f /usr/sbin/sysctl ]]; then
          # ensure sysctl is installed
          if [[ "$GROUP4B_INSTALLED" != 'y' ]]; then
            yum -y install procps-ng
          fi
        fi
        if [ -d /etc/sysctl.d ]; then
            # centos 7
            touch /etc/sysctl.d/101-sysctl.conf
            if [[ "$(grep 'centminmod added' /etc/sysctl.d/101-sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
            # raise hashsize for conntrack entries
            echo 65536 > /sys/module/nf_conntrack/parameters/hashsize
            if [[ "$(grep 'hashsize' /etc/rc.local >/dev/null 2>&1; echo $?)" != '0' ]]; then
              echo "echo 65536 > /sys/module/nf_conntrack/parameters/hashsize" >> /etc/rc.local
            fi
            # nf_conntrack_helper defaults to 0 from kernel 4.7 and is gone from 6.0,
            # so only EL7's 3.10 kernel needs it set (tcp_tw_recycle is gated below).
            NF_CTHELPER_SYSCTL=''
            if [[ "$CENTOS_SEVEN" = '7' ]]; then
              NF_CTHELPER_SYSCTL='net.netfilter.nf_conntrack_helper=0'
            fi
cat >> "/etc/sysctl.d/101-sysctl.conf" <<EOF
# centminmod added
kernel.pid_max=$TCP_PID_MAX
kernel.printk=4 1 1 7
fs.nr_open=12000000
fs.file-max=9000000
net.core.wmem_max=16777216
net.core.rmem_max=16777216
net.ipv4.tcp_rmem=8192 87380 16777216                                          
net.ipv4.tcp_wmem=8192 65536 16777216
net.core.netdev_max_backlog=65536
net.core.somaxconn=$TCP_BACKLOG
net.core.optmem_max=$TCP_OPTMEM_MAX
net.ipv4.tcp_fin_timeout=30
net.ipv4.tcp_keepalive_intvl=30
net.ipv4.tcp_keepalive_probes=3
net.ipv4.tcp_keepalive_time=240
net.ipv4.tcp_max_syn_backlog=$TCP_BACKLOG
net.ipv4.tcp_sack=1
net.ipv4.tcp_syn_retries=3
net.ipv4.tcp_synack_retries = 2
net.ipv4.tcp_tw_reuse = 0
net.ipv4.tcp_max_tw_buckets = 1440000
vm.swappiness=10
vm.min_free_kbytes=65536
net.ipv4.ip_local_port_range=1024 65535
net.ipv4.tcp_slow_start_after_idle=0
net.ipv4.tcp_limit_output_bytes=65536
net.ipv4.tcp_rfc1337=1
net.ipv4.conf.all.accept_redirects = 0
net.ipv4.conf.all.accept_source_route = 0
net.ipv4.conf.all.log_martians = 1
net.ipv4.conf.all.rp_filter = 1
net.ipv4.conf.all.secure_redirects = 0
net.ipv4.conf.all.send_redirects = 0
net.ipv4.conf.default.accept_redirects = 0
net.ipv4.conf.default.accept_source_route = 0
net.ipv4.conf.default.log_martians = 1
net.ipv4.conf.default.rp_filter = 1
net.ipv4.conf.default.secure_redirects = 0
net.ipv4.conf.default.send_redirects = 0
net.ipv4.icmp_echo_ignore_broadcasts = 1
net.ipv4.icmp_ignore_bogus_error_responses = 1
$NF_CTHELPER_SYSCTL
net.nf_conntrack_max = 524288
net.netfilter.nf_conntrack_tcp_timeout_established = 28800
net.netfilter.nf_conntrack_generic_timeout = 60
net.ipv4.tcp_challenge_ack_limit = 999999999
net.ipv4.tcp_mtu_probing = 1
net.ipv4.tcp_base_mss = 1024
net.unix.max_dgram_qlen = 4096
EOF
        # H6: net.ipv4.tcp_tw_recycle was removed from the kernel in 4.12
        # (2017). It still exists on EL7 (kernel 3.10) but not on EL8
        # (4.18), EL9 (5.14), EL10 (6.12). Gate the write on file
        # existence so `/sbin/sysctl --system` does not error on
        # post-4.12 kernels (which would prevent downstream tunables in
        # the same file from applying when systemd-sysctl is strict).
        if [ -f /proc/sys/net/ipv4/tcp_tw_recycle ]; then
          echo "net.ipv4.tcp_tw_recycle = 0" >> /etc/sysctl.d/101-sysctl.conf
        fi
        # Set higher watchdog threshold for AMD EPYC processors
        if awk '/model name.*AMD EPYC/ {exit 0} END {exit 1}' /proc/cpuinfo; then
          echo "kernel.watchdog_thresh = 20" >> /etc/sysctl.d/101-sysctl.conf
        fi
        /sbin/sysctl --system
            fi           
        fi
    else
        # centos 6
        if [[ "$(grep 'centminmod added' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
            # raise hashsize for conntrack entries
            echo 65536 > /sys/module/nf_conntrack/parameters/hashsize
            if [[ "$(grep 'hashsize' /etc/rc.local >/dev/null 2>&1; echo $?)" != '0' ]]; then
              echo "echo 65536 > /sys/module/nf_conntrack/parameters/hashsize" >> /etc/rc.local
            fi
cat >> "/etc/sysctl.conf" <<EOF
# centminmod added
kernel.pid_max=65536
kernel.printk=4 1 1 7
fs.nr_open=12000000
fs.file-max=9000000
net.core.wmem_max=16777216
net.core.rmem_max=16777216
net.ipv4.tcp_rmem=8192 87380 16777216                                          
net.ipv4.tcp_wmem=8192 65536 16777216
net.core.netdev_max_backlog=65536
net.core.somaxconn=65535
net.core.optmem_max=8192
net.ipv4.tcp_fin_timeout=30
net.ipv4.tcp_keepalive_intvl=30
net.ipv4.tcp_keepalive_probes=3
net.ipv4.tcp_keepalive_time=240
net.ipv4.tcp_max_syn_backlog=65536
net.ipv4.tcp_sack=1
net.ipv4.tcp_syn_retries=3
net.ipv4.tcp_synack_retries = 2
net.ipv4.tcp_tw_recycle = 0
net.ipv4.tcp_tw_reuse = 0
net.ipv4.tcp_max_tw_buckets = 1440000
vm.swappiness=10
vm.min_free_kbytes=65536
net.ipv4.ip_local_port_range=1024 65535
net.ipv4.tcp_slow_start_after_idle=0
net.ipv4.tcp_rfc1337=1
net.ipv4.conf.all.accept_redirects = 0
net.ipv4.conf.all.accept_source_route = 0
net.ipv4.conf.all.log_martians = 1
net.ipv4.conf.all.rp_filter = 1
net.ipv4.conf.all.secure_redirects = 0
net.ipv4.conf.all.send_redirects = 0
net.ipv4.conf.default.accept_redirects = 0
net.ipv4.conf.default.accept_source_route = 0
net.ipv4.conf.default.log_martians = 1
net.ipv4.conf.default.rp_filter = 1
net.ipv4.conf.default.secure_redirects = 0
net.ipv4.conf.default.send_redirects = 0
net.ipv4.icmp_echo_ignore_broadcasts = 1
net.ipv4.icmp_ignore_bogus_error_responses = 1
net.netfilter.nf_conntrack_helper=0
net.nf_conntrack_max = 524288
net.netfilter.nf_conntrack_tcp_timeout_established = 28800
net.netfilter.nf_conntrack_generic_timeout = 60
net.ipv4.tcp_challenge_ack_limit = 999999999
net.ipv4.tcp_mtu_probing = 1
net.ipv4.tcp_base_mss = 1024
EOF
sysctl -p
        fi
    fi # centos 6 or 7
fi
}

if [ ! -d "$DIR_TMP" ]; then
  mkdir -p $DIR_TMP
fi

DEF=${1:-novalue}

# EL8+ dnf fetches metadata for new or changed repos itself; a clean here only
# forces a full re-download of the metadata dnf update --refresh just fetched
if [[ "$CENTOS_EIGHT" != '8' && "$CENTOS_NINE" != '9' && "$CENTOS_TEN" != '10' ]]; then
  yum clean all
fi
opt_tcp

if [[ ! -f /usr/bin/git || ! -f /usr/bin/bc || ! -f /usr/bin/wget || ! -f /bin/nano || ! -f /usr/bin/unzip || ! -f /usr/bin/applydeltarpm ]]; then
  firstyuminstallstarttime=$(TZ=UTC date +%s.%N)
  # skip_broken_report only reports dnf.log lines written after this point
  SKIP_BROKEN_DNFLOG_LINE=$(wc -l 2>/dev/null < /var/log/dnf.log || echo 0)
  echo
  echo "installing yum packages..."
  echo

  # do not install yum fastmirror plugin if not enough detected system memory available
  # for yum fastmirror operation
  if [[ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -ge '1018000' && "$CENTOS_SEVEN" = '7' ]]; then
    time $YUMDNFBIN -y install yum-plugin-fastestmirror yum-plugin-security
    sar_call
  elif [[ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -ge '263000' && "$CENTOS_SIX" = '6' ]]; then
    time $YUMDNFBIN -y install yum-plugin-fastestmirror yum-plugin-security
    sar_call
  fi

  if [[ -f /etc/machine-info && "$(grep -qi 'OVH bhs' /etc/machine-info; echo $?)" -eq '0' ]]; then
    # detected OVH BHS based server so disable slower babylon network mirror
    # https://community.centminmod.com/posts/47320/
    if [[ "$CENTOS_SEVEN" = '7' && -f /etc/yum/pluginconf.d/fastestmirror.conf ]]; then
      echo "exclude=ca.mirror.babylon.network" >> /etc/yum/pluginconf.d/fastestmirror.conf
      cat /etc/yum/pluginconf.d/fastestmirror.conf
    fi
    # if [[ -f /etc/dnf/dnf.conf && "$(grep -qw 'exclude' /etc/dnf/dnf.conf; echo $?)" -eq '0' ]]; then
    #   echo "exclude=ca.mirror.babylon.network" >> /etc/dnf/dnf.conf
    # fi
    if [[ "$CENTOS_SEVEN" = '7' ]]; then
      if [[ "$(uname -m)" = 'x86_64' ]]; then
        if [ -f /var/cache/yum/x86_64/7/timedhosts.txt ]; then
          sed -i 's|centos.bhs.mirrors.ovh.net .*|centos.bhs.mirrors.ovh.net 0.000115046005249|' /var/cache/yum/x86_64/7/timedhosts.txt
        fi
      fi
    else
      if [[ "$(uname -m)" = 'x86_64' ]]; then
        if [ -f /var/cache/yum/timedhosts.txt ]; then
          sed -i 's|centos.bhs.mirrors.ovh.net .*|centos.bhs.mirrors.ovh.net 0.000115046005249|' /var/cache/yum/timedhosts.txt
        fi
      else
        if [ -f /var/cache/yum/i386/6/timedhosts.txt ]; then
          sed -i 's|centos.bhs.mirrors.ovh.net .*|centos.bhs.mirrors.ovh.net 0.000110046005249|' /var/cache/yum/i386/6/timedhosts.txt
        fi
      fi
    fi
  fi

  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
    if [[ $(rpm -q nmap-ncat >/dev/null 2>&1; echo $?) != '0' ]]; then
      time $YUMDNFBIN -y install nmap-ncat${DISABLEREPO_DNF}
      sar_call
    fi
  else
    if [[ $(rpm -q nc >/dev/null 2>&1; echo $?) != '0' ]]; then
      time $YUMDNFBIN -y install nc libgcj
      sar_call
    fi
  fi

  # ensure ipset doesn't get caught in autoremove list
  # https://community.centminmod.com/posts/48144/
  KERNEL_NUMERICVER=$(uname -r | awk -F. '{ printf("%d%03d%03d%03d\n", $1,$2,$3,$4); }')
  if [ -f /proc/user_beancounters ]; then
    USER_PKGS=""
  elif [[ -f /proc/user_beancounters && "$KERNEL_NUMERICVER" -ge '3000000000' ]]; then
    USER_PKGS=" ipset ipset-devel"  
  else
    USER_PKGS=" ipset ipset-devel"
  fi

if [[ "$CENTOS_TEN" -eq '10' ]]; then
  #########################################################
  # EL10 CURL INSTALLER BATCH OPTIMIZATION
  # Organized package installation for better progress tracking
  # Matches git clone path batch optimization structure
  # Total packages: ~200 split into 3 phases
  #########################################################

  echo "*************************************************"
  echo "* EL10 Curl Installer: Batch Package Installation"
  echo "* Phase 1/3: Core Development Tools (~95 packages)"
  echo "*************************************************"
  CURL_BATCH1_START=$(date +%s)
  # EPEL first: screen and other EPEL packages in phases 1-3
  time $YUMDNFBIN -y install epel-release${DISABLEREPO_DNF}

  # Group 1: Core Development Tools
  # Compilers, system tools, perl modules, network utilities
  time $YUMDNFBIN -y install \
    virt-what gawk unzip bc wget lynx screen ca-certificates yum-utils bash plocate \
    subversion rsyslog dos2unix boost-program-options net-tools imake bind-utils \
    libatomic_ops-devel time coreutils autoconf cronie crontabs cronie-anacron gcc gcc-c++ \
    automake libtool make libXext-devel patch sysstat openssh flex bison file \
    libtool-ltdl-devel krb5-devel libXpm-devel nano gmp-devel aspell-devel numactl lsof \
    pkgconfig gdbm-devel tk-devel bluez-libs-devel iptables-nft iptables-nft-services \
    iptables-libs iptables-utils rrdtool diffutils which perl-Math-BigInt perl-Test-Simple \
    perl-ExtUtils-Embed perl-ExtUtils-MakeMaker perl-Time-HiRes perl-libwww-perl \
    perl-Net-SSLeay cyrus-imapd cyrus-sasl-md5 cyrus-sasl-plain strace cmake git \
    net-snmp-libs net-snmp-utils iotop perl-FindBin perl-diagnostics systemd-devel \
    systemd-libs open-sans-fonts libidn2-devel libpsl-devel gpgme-devel gnutls-devel \
    acl libacl-devel attr libattr-devel lz4-devel libuuid-devel sqlite-devel \
    s-nail perl-LWP-Protocol-https${DISABLEREPO_DNF} --skip-broken
  skip_broken_report "EL10 Phase 1/3 development tools"

  CURL_BATCH1_END=$(date +%s)
  CURL_BATCH1_DURATION=$((CURL_BATCH1_END - CURL_BATCH1_START))
  echo "*************************************************"
  echo "* Phase 1 completed in ${CURL_BATCH1_DURATION} seconds"
  echo "*************************************************"

  echo "*************************************************"
  echo "* Phase 2/3: Development Library Pairs (~60 packages)"
  echo "*************************************************"
  CURL_BATCH2_START=$(date +%s)

  # Group 2: Development Library Pairs
  # Base libraries + corresponding -devel packages
  time $YUMDNFBIN -y install \
    libvpx libvpx-devel t1lib t1lib-devel expect readline readline-devel \
    libedit libedit-devel libxslt libxslt-devel openssl openssl-devel curl curl-devel \
    openldap openldap-devel zlib zlib-devel gd gd-devel \
    gettext gettext-devel libidn libidn-devel libjpeg libjpeg-devel libpng libpng-devel \
    freetype freetype-devel libxml2 libxml2-devel glib2 glib2-devel bzip2 bzip2-devel \
    ncurses ncurses-devel e2fsprogs e2fsprogs-devel cyrus-sasl cyrus-sasl-devel \
    pam pam-devel libaio libaio-devel libevent libevent-devel recode recode-devel \
    libtidy libtidy-devel net-snmp net-snmp-devel enchant2 enchant2-devel lua lua-devel${DISABLEREPO_DNF} --skip-broken
  skip_broken_report "EL10 Phase 2/3 development library pairs"

  CURL_BATCH2_END=$(date +%s)
  CURL_BATCH2_DURATION=$((CURL_BATCH2_END - CURL_BATCH2_START))
  echo "*************************************************"
  echo "* Phase 2 completed in ${CURL_BATCH2_DURATION} seconds"
  echo "*************************************************"

  echo "*************************************************"
  echo "* Phase 3/3: Graphics and X11 Libraries (~45 packages)"
  echo "*************************************************"
  CURL_BATCH3_START=$(date +%s)

  # Group 3: Graphics, X11, and Image Processing Libraries
  time $YUMDNFBIN -y install \
    OpenEXR-devel OpenEXR-libs atk cups-libs fftw-libs-double fribidi gdk-pixbuf2 \
    ghostscript-devel graphviz gtk2 hicolor-icon-theme ilmbase-devel \
    jasper-devel jasper-libs jbigkit-devel jbigkit-libs lcms2 lcms2-devel libICE-devel \
    libSM-devel libXaw libXcomposite libXcursor libXdamage-devel libXfixes-devel libXi \
    libXinerama libXmu libXrandr libXt-devel libXxf86vm-devel libdrm-devel libfontenc \
    librsvg2 libtiff libtiff-devel libwebp libwebp-devel libwmf-lite mesa-libGL-devel \
    mesa-libGLU mesa-libGLU-devel poppler-data urw-fonts xorg-x11-font-utils${USER_PKGS}${DISABLEREPO_DNF} --skip-broken
  skip_broken_report "EL10 Phase 3/3 graphics and X11 libraries"

  CURL_BATCH3_END=$(date +%s)
  CURL_BATCH3_DURATION=$((CURL_BATCH3_END - CURL_BATCH3_START))
  echo "*************************************************"
  echo "* Phase 3 completed in ${CURL_BATCH3_DURATION} seconds"
  echo "* Total Phase 1-3 time: $((CURL_BATCH1_DURATION + CURL_BATCH2_DURATION + CURL_BATCH3_DURATION)) seconds"
  echo "*************************************************"
elif [[ "$CENTOS_NINE" -eq '9' ]]; then
  # EPEL first: screen, libc-client, libtidy etc in this batch are EPEL packages
  time $YUMDNFBIN -y install epel-release${DISABLEREPO_DNF}
  time $YUMDNFBIN -y install perl-FindBin perl-diagnostics libc-client libc-client-devel systemd-devel systemd-libs open-sans-fonts libidn2-devel libpsl-devel gpgme-devel gnutls-devel virt-what acl libacl-devel attr libattr-devel lz4-devel gawk unzip libuuid-devel sqlite-devel bc wget lynx screen ca-certificates yum-utils bash mlocate subversion rsyslog dos2unix boost-program-options net-tools imake bind-utils libatomic_ops-devel time coreutils autoconf cronie crontabs cronie-anacron gcc gcc-c++ automake libtool make libXext-devel unzip patch sysstat openssh flex bison file libtool-ltdl-devel krb5-devel libXpm-devel nano gmp-devel aspell-devel numactl lsof pkgconfig gdbm-devel tk-devel bluez-libs-devel iptables-nft iptables-nft-services iptables-libs iptables-utils rrdtool diffutils which perl-Math-BigInt perl-Test-Simple perl-ExtUtils-Embed perl-ExtUtils-MakeMaker perl-Time-HiRes perl-libwww-perl perl-Net-SSLeay cyrus-imapd cyrus-sasl-md5 cyrus-sasl-plain strace cmake git net-snmp-libs net-snmp-utils iotop libvpx libvpx-devel t1lib t1lib-devel expect readline readline-devel libedit libedit-devel libxslt libxslt-devel openssl openssl-devel curl curl-devel openldap openldap-devel zlib zlib-devel gd gd-devel pcre pcre-devel gettext gettext-devel libidn libidn-devel libjpeg libjpeg-devel libpng libpng-devel freetype freetype-devel libxml2 libxml2-devel glib2 glib2-devel bzip2 bzip2-devel ncurses ncurses-devel e2fsprogs e2fsprogs-devel libc-client libc-client-devel cyrus-sasl cyrus-sasl-devel pam pam-devel libaio libaio-devel libevent libevent-devel recode recode-devel libtidy libtidy-devel net-snmp net-snmp-devel enchant enchant-devel lua lua-devel s-nail perl-LWP-Protocol-https OpenEXR-devel OpenEXR-libs atk cups-libs fftw-libs-double fribidi gdk-pixbuf2 ghostscript-devel gl-manpages graphviz gtk2 hicolor-icon-theme ilmbase ilmbase-devel jasper-devel jasper-libs jbigkit-devel jbigkit-libs lcms2 lcms2-devel libICE-devel libSM-devel libXaw libXcomposite libXcursor libXdamage-devel libXfixes-devel libXi libXinerama libXmu libXrandr libXt-devel libXxf86vm-devel libdrm-devel libfontenc librsvg2 libtiff libtiff-devel libwebp libwebp-devel libwmf-lite mesa-libGL-devel mesa-libGLU mesa-libGLU-devel poppler-data urw-fonts xorg-x11-font-utils${USER_PKGS}${DISABLEREPO_DNF} --skip-broken
  skip_broken_report "EL9 legacy combined batch"
elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  # EPEL first: screen, libc-client, libtidy etc in this batch are EPEL packages
  time $YUMDNFBIN -y install epel-release${DISABLEREPO_DNF}
  time $YUMDNFBIN -y install perl-FindBin libc-client libc-client-devel systemd-devel systemd-libs open-sans-fonts libidn2-devel libpsl-devel gpgme-devel gnutls-devel virt-what acl libacl-devel attr libattr-devel lz4-devel gawk unzip libuuid-devel sqlite-devel bc wget lynx screen ca-certificates yum-utils bash mlocate subversion rsyslog dos2unix boost-program-options net-tools imake bind-utils libatomic_ops-devel time coreutils autoconf cronie crontabs cronie-anacron gcc gcc-c++ automake libtool make libXext-devel unzip patch sysstat openssh flex bison file libtool-ltdl-devel krb5-devel libXpm-devel nano gmp-devel aspell-devel numactl lsof pkgconfig gdbm-devel tk-devel bluez-libs-devel iptables* rrdtool diffutils which perl-Math-BigInt perl-Test-Simple perl-ExtUtils-Embed perl-ExtUtils-MakeMaker perl-Time-HiRes perl-libwww-perl perl-Net-SSLeay cyrus-imapd cyrus-sasl-md5 cyrus-sasl-plain strace cmake git net-snmp-libs net-snmp-utils iotop libvpx libvpx-devel expect readline readline-devel libedit libedit-devel libxslt libxslt-devel openssl openssl-devel curl curl-devel openldap openldap-devel zlib zlib-devel gd gd-devel pcre pcre-devel gettext gettext-devel libidn libidn-devel libjpeg libjpeg-devel libpng libpng-devel freetype freetype-devel libxml2 libxml2-devel glib2 glib2-devel bzip2 bzip2-devel ncurses ncurses-devel e2fsprogs e2fsprogs-devel libc-client libc-client-devel cyrus-sasl cyrus-sasl-devel pam pam-devel libaio libaio-devel libevent libevent-devel recode recode-devel libtidy libtidy-devel net-snmp net-snmp-devel enchant enchant-devel lua lua-devel mailx perl-LWP-Protocol-https OpenEXR-devel OpenEXR-libs atk cups-libs fftw-libs-double fribidi gdk-pixbuf2 ghostscript-devel gl-manpages graphviz gtk2 hicolor-icon-theme ilmbase ilmbase-devel jasper-devel jasper-libs jbigkit-devel jbigkit-libs lcms2 lcms2-devel libICE-devel libSM-devel libXaw libXcomposite libXcursor libXdamage-devel libXfixes-devel libXi libXinerama libXmu libXrandr libXt-devel libXxf86vm-devel libdrm-devel libfontenc librsvg2 libtiff libtiff-devel libwebp libwebp-devel libwmf-lite mesa-libGL-devel mesa-libGLU mesa-libGLU-devel poppler-data urw-fonts xorg-x11-font-utils${USER_PKGS}${DISABLEREPO_DNF} --skip-broken
  skip_broken_report "EL8 legacy combined batch"
else
  time $YUMDNFBIN -y install systemd-libs open-sans-fonts virt-what acl libacl-devel attr libattr-devel lz4-devel python-devel gawk unzip pyOpenSSL python-dateutil libuuid-devel sqlite-devel bc wget lynx screen deltarpm ca-certificates yum-utils bash mlocate subversion rsyslog dos2unix boost-program-options net-tools imake bind-utils libatomic_ops-devel time coreutils autoconf cronie crontabs cronie-anacron gcc gcc-c++ automake libtool make libXext-devel unzip patch sysstat openssh flex bison file libtool-ltdl-devel krb5-devel libXpm-devel nano gmp-devel aspell-devel numactl lsof pkgconfig gdbm-devel tk-devel bluez-libs-devel iptables* rrdtool diffutils which perl-Test-Simple perl-ExtUtils-Embed perl-ExtUtils-MakeMaker perl-Time-HiRes perl-libwww-perl perl-Crypt-SSLeay perl-Net-SSLeay cyrus-imapd cyrus-sasl-md5 cyrus-sasl-plain strace cmake git net-snmp-libs net-snmp-utils iotop libvpx libvpx-devel t1lib t1lib-devel expect expect-devel readline readline-devel libedit libedit-devel libxslt libxslt-devel openssl openssl-devel curl curl-devel openldap openldap-devel zlib zlib-devel gd gd-devel pcre pcre-devel gettext gettext-devel libidn libidn-devel libjpeg libjpeg-devel libpng libpng-devel freetype freetype-devel libxml2 libxml2-devel glib2 glib2-devel bzip2 bzip2-devel ncurses ncurses-devel e2fsprogs e2fsprogs-devel libc-client libc-client-devel cyrus-sasl cyrus-sasl-devel pam pam-devel libaio libaio-devel libevent libevent-devel recode recode-devel libtidy libtidy-devel net-snmp net-snmp-devel enchant enchant-devel lua lua-devel mailx perl-LWP-Protocol-https OpenEXR-devel OpenEXR-libs atk cups-libs fftw-libs-double fribidi gdk-pixbuf2 ghostscript-devel ghostscript-fonts gl-manpages graphviz gtk2 hicolor-icon-theme ilmbase ilmbase-devel jasper-devel jasper-libs jbigkit-devel jbigkit-libs lcms2 lcms2-devel libICE-devel libSM-devel libXaw libXcomposite libXcursor libXdamage-devel libXfixes-devel libXfont libXi libXinerama libXmu libXrandr libXt-devel libXxf86vm-devel libdrm-devel libfontenc librsvg2 libtiff libtiff-devel libwebp libwebp-devel libwmf-lite mesa-libGL-devel mesa-libGLU mesa-libGLU-devel poppler-data urw-fonts xorg-x11-font-utils${USER_PKGS}${DISABLEREPO_DNF}
fi
  sar_call
  # allows curl install to skip checking for already installed yum packages 
  # later on in initial curl installations
  touch /tmp/curlinstaller-yum
  time $YUMDNFBIN -y install epel-release${DISABLEREPO_DNF}
  # $YUMDNFBIN makecache fast
  sar_call
  if [[ "$CENTOS_TEN" = '10' ]]; then
    #########################################################
    # EL10 CURL INSTALLER: Phase 4 - Utility and Compression Tools
    # Split into standard packages and REMI repository packages
    #########################################################

    echo "*************************************************"
    echo "* Phase 4/5: Utility and Compression Tools"
    echo "*************************************************"
    CURL_BATCH4_START=$(date +%s)

    # Group 4A: Standard utility packages (32 packages)
    # Conditionally skip kernel-headers if ELRepo kernel headers detected
    if [[ "$SKIP_KERNEL_HEADERS" != 'y' ]]; then
      KERNEL_PKGS="kernel-headers kernel-devel"
    else
      KERNEL_PKGS=""
    fi
    # checksec (GitHub binary), plocate (phase 1) and the Remi-only libmcrypt
    # and oniguruma5php are installed later; pngquant has no EL10 package
    time $YUMDNFBIN -y install \
      systemd-libs xxhash-devel libzstd xxhash libzstd-devel datamash qrencode \
      jq jemalloc jemalloc-devel mold zstd libraqm \
      figlet moreutils nghttp2 libnghttp2 libnghttp2-devel \
      optipng jpegoptim pwgen pigz pbzip2 xz pxz lz4 \
      bash-completion re2c ${KERNEL_PKGS}${DISABLEREPO_DNF} \
      --skip-broken --allowerasing
    skip_broken_report "EL10 Phase 4 utility"

    CURL_BATCH4_END=$(date +%s)
    CURL_BATCH4_DURATION=$((CURL_BATCH4_END - CURL_BATCH4_START))
    echo "*************************************************"
    echo "* Phase 4 completed in ${CURL_BATCH4_DURATION} seconds"
    echo "*************************************************"
    if [ ! -f /usr/lib64/libjemalloc.so ]; then
      # L3: jemalloc RPM filenames are pinned to a specific Fedora EPEL10
      # release. Extracted to variables so the version bump is a single
      # point of edit when EPEL refreshes the package. Verify the current
      # versions at https://dl.fedoraproject.org/pub/epel/10/Everything/x86_64/Packages/j/
      JEMALLOC_RPM_VER='5.3.0-10.el10_1'
      JEMALLOC_RPM_BASE_URL='https://dl.fedoraproject.org/pub/epel/10/Everything/x86_64/Packages/j'
      wget -q "${JEMALLOC_RPM_BASE_URL}/jemalloc-${JEMALLOC_RPM_VER}.x86_64.rpm" -O "/svr-setup/jemalloc-${JEMALLOC_RPM_VER}.x86_64.rpm"
      wget -q "${JEMALLOC_RPM_BASE_URL}/jemalloc-devel-${JEMALLOC_RPM_VER}.x86_64.rpm" -O "/svr-setup/jemalloc-devel-${JEMALLOC_RPM_VER}.x86_64.rpm"
      yum -y localinstall "/svr-setup/jemalloc-${JEMALLOC_RPM_VER}.x86_64.rpm" "/svr-setup/jemalloc-devel-${JEMALLOC_RPM_VER}.x86_64.rpm"
    fi
    libc_fix
    if [ -f /usr/bin/pip ]; then
      PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install --upgrade pip
    fi
    sar_call
  elif [[ "$CENTOS_NINE" = '9' ]]; then
    # Conditionally skip kernel-headers if ELRepo kernel headers detected
    if [[ "$SKIP_KERNEL_HEADERS" != 'y' ]]; then
      KERNEL_PKGS="kernel-headers kernel-devel"
    else
      KERNEL_PKGS=""
    fi
    # L10: `--enablerepo=remi` here depends on remi-release being installed
    # later by inc/* during the centmin.sh install handoff. During this
    # phase it may no-op; afterwards remi-modular is fully usable.
    time $YUMDNFBIN -y install checksec systemd-libs xxhash-devel libzstd xxhash libzstd-devel datamash qrencode jq jemalloc jemalloc-devel zstd libmcrypt libmcrypt-devel libraqm figlet moreutils nghttp2 libnghttp2 libnghttp2-devel pngquant optipng jpegoptim pwgen pigz pbzip2 xz pxz lz4 bash-completion mlocate re2c ${KERNEL_PKGS}${DISABLEREPO_DNF} --enablerepo=epel,remi --skip-broken --allowerasing
    skip_broken_report "EL9 Phase 4 utility + REMI"
    libc_fix
    if [ -f /usr/bin/pip ]; then
      PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install --upgrade pip
    fi
    sar_call
  elif [[ "$CENTOS_EIGHT" = '8' ]]; then
    # Conditionally skip kernel-headers if ELRepo kernel headers detected
    if [[ "$SKIP_KERNEL_HEADERS" != 'y' ]]; then
      KERNEL_PKGS="kernel-headers kernel-devel"
    else
      KERNEL_PKGS=""
    fi
    # L10: `--enablerepo=remi` here depends on remi-release being installed
    # later by inc/* during the centmin.sh install handoff. During this
    # phase it may no-op; afterwards remi-modular is fully usable.
    time $YUMDNFBIN -y install checksec systemd-libs xxhash-devel libzstd xxhash libzstd-devel datamash qrencode jq jemalloc jemalloc-devel zstd libmcrypt libmcrypt-devel libraqm figlet moreutils nghttp2 libnghttp2 libnghttp2-devel pngquant optipng jpegoptim pwgen pigz pbzip2 xz pxz lz4 bash-completion mlocate re2c ${KERNEL_PKGS}${DISABLEREPO_DNF} --enablerepo=epel,remi --skip-broken --allowerasing
    skip_broken_report "EL8 Phase 4 utility + REMI"
    libc_fix
    if [ -f /usr/bin/pip ]; then
      PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install --upgrade pip
    fi
    sar_call
  elif [[ "$CENTOS_SEVEN" = '7' ]]; then
    # Conditionally skip kernel-headers if ELRepo kernel headers detected
    if [[ "$SKIP_KERNEL_HEADERS" != 'y' ]]; then
      KERNEL_PKGS="kernel-headers kernel-devel"
    else
      KERNEL_PKGS=""
    fi
    time $YUMDNFBIN -y install checksec systemd-libs xxhash-devel libzstd xxhash libzstd-devel datamash qrencode jq clang clang-devel jemalloc jemalloc-devel zstd python2-pip libmcrypt libmcrypt-devel libraqm oniguruma5php oniguruma5php-devel figlet moreutils nghttp2 libnghttp2 libnghttp2-devel pngquant optipng jpegoptim pwgen pigz pbzip2 xz pxz lz4 bash-completion bash-completion-extras mlocate re2c ${KERNEL_PKGS}${DISABLEREPO_DNF} --enablerepo=epel
    libc_fix
    if [ -f /usr/bin/pip ]; then
      PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install --upgrade pip==20.3.4
    fi
    sar_call
  else
    # Conditionally skip kernel-headers if ELRepo kernel headers detected
    if [[ "$SKIP_KERNEL_HEADERS" != 'y' ]]; then
      KERNEL_PKGS="kernel-headers kernel-devel"
    else
      KERNEL_PKGS=""
    fi
    time $YUMDNFBIN -y install datamash qrencode jq clang clang-devel jemalloc jemalloc-devel zstd python-pip libmcrypt libmcrypt-devel libraqm oniguruma5php oniguruma5php-devel figlet moreutils nghttp2 libnghttp2 libnghttp2-devel pngquant optipng jpegoptim pwgen pigz pbzip2 xz pxz lz4 libJudy bash-completion bash-completion-extras mlocate re2c ${KERNEL_PKGS} cmake28 uw-imap-devel${DISABLEREPO_DNF} --enablerepo=epel
    if [ -f /usr/bin/pip ]; then
      PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install --upgrade pip
    fi
    sar_call
  fi
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    time $YUMDNFBIN -y install GeoIP GeoIP-devel --disablerepo=rpmforge
    sar_call
  elif [[ "$CENTOS_TEN" != '10' ]]; then
    # EL10 GeoIP is Remi-only and installed once Remi is set up
    time $YUMDNFBIN -y install GeoIP GeoIP-devel
    sar_call
  fi
  if [[ "$CENTOS_SIX" = '6' ]]; then
    time $YUMDNFBIN -y install centos-release-cr
    sar_call
    sed -i 's/enabled=1/enabled=0/g' /etc/yum.repos.d/CentOS-CR.repo
    # echo "priority=1" >> /etc/yum.repos.d/CentOS-CR.repo
  fi
  touch ${INSTALLDIR}/curlinstall_yum.txt
  firstyuminstallendtime=$(TZ=UTC date +%s.%N)
fi

if [ -f /etc/selinux/config ]; then
  sed -i 's/SELINUX=enforcing/SELINUX=disabled/g' /etc/selinux/config && setenforce 0
  sed -i 's/SELINUX=permissive/SELINUX=disabled/g' /etc/selinux/config && setenforce 0
fi

yumupdater() {
  yum clean all
  time $YUMDNFBIN -y update
  #time $YUMDNFBIN -y install expect imake bind-utils readline readline-devel libedit libedit-devel libxslt libxslt-devel libatomic_ops-devel time yum-downloadonly coreutils autoconf cronie crontabs cronie-anacron gcc gcc-c++ automake openssl openssl-devel curl curl-devel openldap openldap-devel libtool make libXext-devel unzip patch sysstat zlib zlib-devel libc-client-devel openssh gd gd-devel pcre pcre-devel flex bison file gettext gettext-devel e2fsprogs-devel libtool-libs libtool-ltdl-devel libidn libidn-devel krb5-devel libjpeg libjpeg-devel libpng libpng-devel freetype freetype-devel libxml2 libxml2-devel libXpm-devel glib2 glib2-devel bzip2 bzip2-devel vim-minimal nano ncurses ncurses-devel e2fsprogs gmp-devel pspell-devel aspell-devel numactl lsof pkgconfig gdbm-devel tk-devel bluez-libs-devel iptables* rrdtool diffutils libc-client libc-client-devel which ImageMagick ImageMagick-devel ImageMagick-c++ ImageMagick-c++-devel perl-ExtUtils-MakeMaker perl-Time-HiRes cyrus-sasl cyrus-sasl-devel strace pam pam-devel cmake libaio libaio-devel libevent libevent-devel git
}

install_axel() {
  # EL8+ downloads only use axel when AXEL=y (EL6/7 centmin.sh axelsetup builds it anyway)
  if [[ "$AXEL" != [yY] ]] && [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
    return 0
  fi
  cd $DIR_TMP
  echo "Download $AXEL_LINKFILE ..."
  if [ -s $AXEL_LINKFILE ]; then
    echo "Axel ${AXEL_VER} Archive found, skipping download..." 
  else
    wget -O $AXEL_LINKFILE $AXEL_LINK
    ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
     echo "Error: $AXEL_LINKFILE download failed."
      exit #$ERROR
    else 
      echo "Download $AXEL_LINKFILE done."
    fi
  fi
  if [[ "$(tar -tzf axel-${AXEL_VER}.tar.gz >/dev/null; echo $?)" != '0' ]]; then
    rm -rf /svr-setup/axel-${AXEL_VER}.*
    echo "re-try download form local mirror..."
    wget -O $AXEL_LINKFILE $AXEL_LINKLOCAL
  fi
  tar xzf $AXEL_LINKFILE
  ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
    echo "Error: $AXEL_LINKFILE extraction failed."
    exit #$ERROR
  else 
    echo "$AXEL_LINKFILE valid file."
    echo ""
  fi

  cd axel-${AXEL_VER}
  if [ -f autogen.sh ]; then
    if [ ! -f /usr/bin/autoreconf ]; then
      yum -y -q install autoconf
    fi
  ./autogen.sh
  fi
  ./configure
  make
  make install
  which axel
}

cminstall() {

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Centmin Mod Install"
    fi

cd $INSTALLDIR
  if [[ "$GITINSTALLED" = [yY] ]]; then
    if [[ ! -f "${INSTALLDIR}/centminmod" ]]; then
      getcmstarttime=$(TZ=UTC date +%s.%N)
      echo "git clone Centmin Mod repo..."
      time git clone -b ${branchname} --depth=5 ${CMGIT} centminmod
      getcmendtime=$(TZ=UTC date +%s.%N)
      sar_call
      if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        git config --global pull.rebase false
      fi
      cd centminmod
      chmod +x centmin.sh
    fi
  else
    if [[ ! -f "${DOWNLOAD}" ]]; then
    getcmstarttime=$(TZ=UTC date +%s.%N)
    echo "downloading Centmin Mod..."
    if [[ -f /usr/local/bin/axel && $AXEL = [yY] ]]; then
      /usr/bin/axel https://github.com/centminmod/centminmod/archive/${DOWNLOAD}
    else
      # H4: removed `--no-check-certificate` (GitHub serves valid Let's
      # Encrypt / Sectigo certs). The flag was unnecessarily disabling
      # TLS validation on the largest single download in the script.
      wget https://github.com/centminmod/centminmod/archive/${DOWNLOAD} --tries=3
    fi
    getcmendtime=$(TZ=UTC date +%s.%N)
    rm -rf centminmod-*
    unzip ${DOWNLOAD}
    fi
    #export CUR_DIR
    #export CM_INSTALLDIR
    mv centminmod-${branchname} centminmod
    cd centminmod
    chmod +x centmin.sh
  fi
  GETCMTIME=$(echo "$getcmendtime - $getcmstarttime" | bc)
  echo "$GETCMTIME" > "/root/centminlogs/getcmtime_installtime_${DT}.log"
  GETCMTIME=$(printf "%0.4f\n" $GETCMTIME)
  echo "$GETCMTIME" >> "/root/centminlogs/getcmtime_installtime_${DT}.log"

# disable nginx lua and luajit by uncommenting these 2 lines
#sed -i "s|LUAJIT_GITINSTALL='y'|LUAJIT_GITINSTALL='n'|" centmin.sh
#sed -i "s|ORESTY_LUANGINX='y'|ORESTY_LUANGINX='n'|" centmin.sh

# disable nginx pagespeed module by uncommenting this line
#sed -i "s|NGINX_PAGESPEED=y|NGINX_PAGESPEED=n|" centmin.sh

# disable nginx geoip module by uncommenting this line
#sed -i "s|NGINX_GEOIP=y|NGINX_GEOIP=n|" centmin.sh

# disable nginx vhost traffic stats module by uncommenting this line
#sed -i "s|NGINX_VHOSTSTATS=y|NGINX_VHOSTSTATS=n|" centmin.sh

# disable nginx webdav modules by uncommenting this line
#sed -i "s|NGINX_WEBDAV=y|NGINX_WEBDAV=n|" centmin.sh

# disable openresty additional nginx modules by uncommenting this line
#sed -i "s|NGINX_OPENRESTY='y'|NGINX_OPENRESTY='n'|" centmin.sh

# switch back to OpenSSL instead of LibreSSL for Nginx
#sed -i "s|LIBRESSL_SWITCH='y'|LIBRESSL_SWITCH='n'|" centmin.sh

# siwtch back to Libmemcached source compile instead of YUM repo install
#sed -i "s|LIBMEMCACHED_YUM='y'|LIBMEMCACHED_YUM='n'|" centmin.sh

# disable PHP redis extension
#sed -i "s|PHPREDIS='y'|PHPREDIS='n'|" centmin.sh

# switch from PHP 5.4.41 to 5.6.9 default with Zend Opcache
if [[ "$CENTOS_TEN" -eq '10' ]]; then
  PHPVERLATEST=$(curl -${ipv_forceopt}sL https://www.php.net/downloads.php?source=Y| grep -E -o "php-[0-9.]+\.tar[.a-z]*" | grep -v '.asc' | awk -F "php-" '/.tar.gz$/ {print $2}' | sed -e 's|.tar.gz||g' | uniq | grep '8.3' | head -n1)
elif [[ "$CENTOS_NINE" -eq '9' ]]; then
  PHPVERLATEST=$(curl -${ipv_forceopt}sL https://www.php.net/downloads.php?source=Y| grep -E -o "php-[0-9.]+\.tar[.a-z]*" | grep -v '.asc' | awk -F "php-" '/.tar.gz$/ {print $2}' | sed -e 's|.tar.gz||g' | uniq | grep '8.3' | head -n1)
elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  PHPVERLATEST=$(curl -${ipv_forceopt}sL https://www.php.net/downloads.php?source=Y| grep -E -o "php-[0-9.]+\.tar[.a-z]*" | grep -v '.asc' | awk -F "php-" '/.tar.gz$/ {print $2}' | sed -e 's|.tar.gz||g' | uniq | grep '8.3' | head -n1)
else
  PHPVERLATEST=$(curl -${ipv_forceopt}sL https://www.php.net/downloads.php?source=Y| grep -E -o "php-[0-9.]+\.tar[.a-z]*" | grep -v '.asc' | awk -F "php-" '/.tar.gz$/ {print $2}' | sed -e 's|.tar.gz||g' | uniq | grep '8.1' | head -n1)
fi
if [[ "$CENTOS_TEN" -eq '10' ]]; then
  PHPVERLATEST=${PHPVERLATEST:-"8.3.38"}
elif [[ "$CENTOS_NINE" -eq '9' ]]; then
  PHPVERLATEST=${PHPVERLATEST:-"8.3.38"}
elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
  PHPVERLATEST=${PHPVERLATEST:-"8.3.38"}
else
  PHPVERLATEST=${PHPVERLATEST:-"8.1.34"}
fi
sed -i "s|^PHP_VERSION='.*'|PHP_VERSION='$PHPVERLATEST'|" centmin.sh
sed -i "s|ZOPCACHEDFT='n'|ZOPCACHEDFT='y'|" centmin.sh

# disable axivo yum repo
#sed -i "s|AXIVOREPO_DISABLE=n|AXIVOREPO_DISABLE=y|" centmin.sh

# bypass initial setup email prompt
mkdir -p /etc/centminmod/
if [[ "$LOWMEM_INSTALL" = [yY] ]]; then
  append_config_if_missing "LOWMEM_INSTALL='y'"
fi
echo "1" > /etc/centminmod/email-primary.ini
echo "2" > /etc/centminmod/email-secondary.ini
echo "${INSTALLDIR}/centminmod"
cd "${INSTALLDIR}/centminmod"
sed -i 's|TESTEDCENTOSVER='9.3'|TESTEDCENTOSVER='9.3'|' centmin.sh
./centmin.sh install
echo $? > "$CMM_RC_FILE"
sar_call
echo "./centmin.sh install completion"
rm -rf /etc/centminmod/email-primary.ini
rm -rf /etc/centminmod/email-secondary.ini

    # setup command shortcut aliases 
    # given the known download location
    # updated method for cmdir and centmin shorcuts
    echo
    echo "/root/.bashrc modifications"
    sed -i '/cmdir=/d' /root/.bashrc
    sed -i '/centmin=/d' /root/.bashrc
    if [ -f /usr/bin/cmdir ]; then
      rm -rf /usr/bin/cmdir
    fi
    echo "alias command setup"
    alias cmdir="pushd /usr/local/src/centminmod"
    echo "alias cmdir='pushd /usr/local/src/centminmod'" >> /root/.bashrc
    echo -e "pushd /usr/local/src/centminmod; bash centmin.sh" > /usr/bin/centmin
    if [[ "$(id -u)" -ne '0' ]]; then
      sed -i '/cmdir=/d' $HOME/.bashrc
      sed -i '/centmin=/d' $HOME/.bashrc
      if [ -f /usr/bin/cmdir ]; then
        rm -rf /usr/bin/cmdir
      fi
      alias cmdir="pushd /usr/local/src/centminmod"
      echo "alias cmdir='pushd /usr/local/src/centminmod'" >> $HOME/.bashrc
      echo -e "pushd /usr/local/src/centminmod; bash centmin.sh" > /usr/bin/centmin
    fi
    chmod 0700 /usr/bin/centmin
  echo
  echo "Created command shortcuts:"
  echo "* type cmdir to change to Centmin Mod install directory"
  echo "  at /usr/local/src/centminmod"
  echo "* type centmin call and run centmin.sh"
  echo "  at /usr/local/src/centminmod/centmin.sh"
}

if [[ "$DEF" = 'novalue' ]]; then
  {
  el6_devtoolset
  # devtoolset SCL repo only supports 64bit OSes
  if [[ "$LOWMEM_INSTALL" != [yY] && "$(uname -m)" = 'x86_64' ]]; then
    if [[ "$CHECK_LXD" = [yY] || ! -f /usr/bin/gcc ]]; then
      # lxd containers have minimal default yum packages installed
      $YUMDNFBIN -y install yum-utils cmake which e2fsprogs e2fsprogs-devel bc libuuid libuuid-devel openssl openssl-devel zlib zlib-devel gd gd-devel net-tools bzip2-devel gmp-devel libXext-devel libidn-devel libtool-ltdl-devel openldap-devel bluez-libs-devel gcc gcc-c++ automake libtool make
      $YUMDNFBIN -y install libcurl libcurl-devel
      yum -y reinstall bzip2 bzip2-devel
      yum -y groupinstall "Development tools"
      if [ -f /etc/yum.repos.d/jsynacek-systemd-centos-7.repo ]; then
        SYSTEMD_FACEBOOKRPM='y'
      fi
    fi
    double_check_wget_bc
    source_pcreinstall
    source_wgetinstall
  fi
  install_axel
  fileperm_fixes
  cminstall
} 2>&1 | tee "/root/centminlogs/installer_cmm_${DT}.log"
  CMM_INSTALL_RC=$(cat "$CMM_RC_FILE" 2>/dev/null)
  rm -f "$CMM_RC_FILE"
  if [ "${CMM_INSTALL_RC:-1}" -ne 0 ]; then
    echo
    echo "ERROR: centmin.sh install aborted (exit ${CMM_INSTALL_RC:-unknown})."
    echo "See the end of the newest log in /root/centminlogs/ (ls -lt /root/centminlogs/) for the error. Fix the cause and re-run this installer."
    rm -f /etc/cron.d/cmsar
    exit "${CMM_INSTALL_RC:-1}"
  fi
  echo
  FIRSTYUMINSTALLTIME=$(echo "$firstyuminstallendtime - $firstyuminstallstarttime" | bc)
  FIRSTYUMINSTALLTIME=$(printf "%0.4f\n" $FIRSTYUMINSTALLTIME)

  #touch ${CENTMINLOGDIR}/firstyum_installtime_${DT}.log
  echo "" > "/root/centminlogs/firstyum_installtime_${DT}.log"
  {
echo "---------------------------------------------------------------------------"
  echo "Total Curl Installer YUM or DNF Time: $FIRSTYUMINSTALLTIME seconds" >> "/root/centminlogs/firstyum_installtime_${DT}.log"
  tail -1 /root/centminlogs/firstyum_installtime_*.log
  tail -1 /root/centminlogs/centminmod_yumtimes_*.log
  DTIME=$(tail -1 /root/centminlogs/centminmod_downloadtimes_*.log)
  DTIME_SEC=$(echo "$DTIME" |awk '{print $7}')
  NTIME=$(tail -1 /root/centminlogs/centminmod_ngxinstalltime_*.log)
  NTIME_SEC=$(echo "$NTIME" |awk '{print $7}')
  CM_INSTALL_TIME_LOG=$(find /root/centminlogs/ -type f -name "*_install.log" | grep -v pcre)
  if [ -f /root/centminlogs/centminmod_phpinstalltime_*.log ]; then
    PTIME=$(tail -1 /root/centminlogs/centminmod_phpinstalltime_*.log)
    PTIME_SEC=$(echo "$PTIME" |awk '{print $7}')
  else
    PTIME_SEC='0'
  fi
  CMTIME=$(tail -1 ${CM_INSTALL_TIME_LOG})
  CMTIME_SEC=$(echo "$CMTIME" |awk '{print $6}')
  CMTIME_SEC=$(printf "%0.4f\n" $CMTIME_SEC)
if [[ "$DNF_ENABLE" = [yY] ]]; then
  CURLT=$(awk '{print $8}' /root/centminlogs/firstyum_installtime_*.log | tail -1)
else
  CURLT=$(awk '{print $8}' /root/centminlogs/firstyum_installtime_*.log | tail -1)
fi
  FPM_CHECK_PGO=$(/usr/local/bin/php -v | grep -o PGO | head -n1)
  if [[ "$FPM_CHECK_PGO" = 'PGO' ]]; then
    DESC_PGO='PGO'
  else
    DESC_PGO=''
  fi
  CT=$(awk '{print $6}' ${CM_INSTALL_TIME_LOG} | tail -1)
  GETCMTIME=$(tail -1 /root/centminlogs/getcmtime_installtime_${DT}.log)
  TT=$(echo "$CURLT + $CT + $GETCMTIME" | bc)
  TT=$(printf "%0.4f\n" $TT)
  ST=$(echo "$CT - ($DTIME_SEC + $NTIME_SEC + $PTIME_SEC)" | bc)
  ST=$(printf "%0.4f\n" $ST)
  echo "Total YUM or DNF + Source Download Time: $(printf "%0.4f\n" $DTIME_SEC)"
  echo "Total Nginx First Time Install Time: $(printf "%0.4f\n" $NTIME_SEC)"
  echo "Total PHP First Time Install Time: $(printf "%0.4f\n" $PTIME_SEC)"
  echo "Download From Github Time: $GETCMTIME"
  echo "Total Time Other eg. source compiles: $ST"
  echo "Total Centmin Mod Install Time: $CMTIME_SEC"
echo "---------------------------------------------------------------------------"
  echo "Total Install Time for curl yum + cm install + zip download: ${TT} seconds"    
echo "---------------------------------------------------------------------------"
  echo "$OS_PRETTY_NAME $(uname -r)"
  echo "$CPUMODEL"; echo "$CPUSPEED"
  echo "PHP VERSION: $(php-config --version) $DESC_PGO"
echo "---------------------------------------------------------------------------"
  echo "Centmin Mod Version: $(cat /etc/centminmod-release)"
  echo "Install Summary Logs: /root/centminlogs/installer_summary_links.log"
echo "---------------------------------------------------------------------------"
} 2>&1 | tee "/root/centminlogs/install_time_stats_${DT}.log"
  cat "/root/centminlogs/install_time_stats_${DT}.log" >> "installer_${DT}.log"
  grep -Ev '\*{6}|shell-init:|csf: |Flushing chain  CC |and iptables DROP|The set with the given name does not exist|csf: IPSET adding|\.{9}|DOPENSSL_PIC|/opt/openssl/share/|fpm-build/libtool|checking for |checking whether |make -f |make\[1\]|make\[2\]|make\[3\]|make\[4\]|make\[5\]|--noexecstack -O3 -m64 -march=native -Wimplicit-fallthrough=0 |install ./include/openssl' "installer_${DT}.log" > "/root/centminlogs/installer_${DT}_minimal.log"
  cp -a "installer_${DT}.log" "/root/centminlogs/installer_${DT}.log"
  echo "Full initial install log: /root/centminlogs/installer_${DT}.log" > /root/centminlogs/installer_summary_links.log
  echo "Minimal initial install log: /root/centminlogs/installer_${DT}_minimal.log" >> /root/centminlogs/installer_summary_links.log
  echo "Initial install time stats: /root/centminlogs/install_time_stats_${DT}.log" >> /root/centminlogs/installer_summary_links.log
  echo "Initial install nginx configure options: /root/centminlogs/$(ls -t /root/centminlogs/ | grep 'nginx-configure-' | tail -1)" >> /root/centminlogs/installer_summary_links.log
  systemstats
  echo -e "Initial install sar stats: \n$(ls -t /root/centminlogs/ | awk '/^sar-/ {print "/root/centminlogs/"$0}')" >> /root/centminlogs/installer_summary_links.log
fi

if [ -f "${INSTALLDIR}/curlinstall_yum.txt" ]; then
  rm -rf "${INSTALLDIR}/curlinstall_yum.txt"
fi

case "$1" in
  install)
    # devtoolset SCL repo only supports 64bit OSes
    if [[ "$LOWMEM_INSTALL" != [yY] && "$(uname -m)" = 'x86_64' ]]; then
      source_pcreinstall
      source_wgetinstall
    fi
    install_axel
    fileperm_fixes
    cminstall
    # per-minute sar cron only during initial install
    rm -f /etc/cron.d/cmsar
    CMM_INSTALL_RC=$(cat "$CMM_RC_FILE" 2>/dev/null)
    rm -f "$CMM_RC_FILE"
    if [ "${CMM_INSTALL_RC:-1}" -ne 0 ]; then
      echo
      echo "ERROR: centmin.sh install aborted (exit ${CMM_INSTALL_RC:-unknown})."
      echo "See the end of the newest log in /root/centminlogs/ (ls -lt /root/centminlogs/) for the error. Fix the cause and re-run this installer."
      exit "${CMM_INSTALL_RC:-1}"
    fi
    ;;
  yumupdate)
    yumupdater
    install_axel
    cminstall
    # per-minute sar cron only during initial install
    rm -f /etc/cron.d/cmsar
    CMM_INSTALL_RC=$(cat "$CMM_RC_FILE" 2>/dev/null)
    rm -f "$CMM_RC_FILE"
    if [ "${CMM_INSTALL_RC:-1}" -ne 0 ]; then
      echo
      echo "ERROR: centmin.sh install aborted (exit ${CMM_INSTALL_RC:-unknown})."
      echo "See the end of the newest log in /root/centminlogs/ (ls -lt /root/centminlogs/) for the error. Fix the cause and re-run this installer."
      exit "${CMM_INSTALL_RC:-1}"
    fi
    ;;
  *)
    if [[ "$DEF" = 'novalue' ]]; then
      echo
    else
      echo "./$0 {install|yumupdate}"
    fi
    ;;
esac