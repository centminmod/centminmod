#!/bin/bash
# the php first in the caller's PATH: cron's wp_updater scripts and menu 22
# run WP-CLI with it, so the update checks below use it too
WPCLI_CALLER_PHP=$(command -v php 2>/dev/null)
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
############################################################################
# Official centminmod.com addon: wpcli.sh installer
# written by George Liu (eva2000) centminmod.com
############################################################################
# http://wp-cli.org/
# WP-CLI is a set of command-line tools for managing WordPress 
# installations. You can update plugins, set up multisite installs, 
# create posts etc
############################################################################
# install instructions
# chmod +x /usr/local/src/centminmod/addons/wpcli.sh
# cd /usr/local/src/centminmod/addons
# ./wpcli.sh install
#
# install, update and cli-update replace /usr/bin/wp only with a WP-CLI
# release whose GPG signature, PHP minimum and --info run all pass under the
# php in the caller's PATH; otherwise the current /usr/bin/wp stays
#
# menu 22 /root/tools/wp_updater_<domain>.sh scripts made before this change
# delete /usr/bin/wp and download it unchecked. List them (read-only):
# ./wpcli.sh check-updaters
# then refresh one at a time (backup kept, other local edits stay):
# ./wpcli.sh fix-updater /root/tools/wp_updater_<domain>.sh
############################################################################
DT=$(date +"%d%m%y-%H%M%S")
# set WPCLI_EXTRAPACKAGES='y' in /etc/centminmod/custom_config.inc if you
# want to install wp-sec and wp-check 3rdparty wp-cli packages
WPCLI_EXTRAPACKAGES='n'
# empty = latest WP-CLI release. For PHP older than 7.2.24 set
# WPCLI_VERSION='2.12.0' (the last 2.x release) in custom_config.inc
WPCLI_VERSION=''
CENTMINLOGDIR='/root/centminlogs'
WPCLIDIR='/root/wpcli'
WPCLI_BIN='/usr/bin/wp'
# /var/run: EL6 has no /run (EL7+ links /var/run to /run)
WPCLI_LOCK='/var/run/centminmod-wpcli-update.lock'
WPCLI_RELEASES='https://github.com/wp-cli/wp-cli/releases'
# "WP-CLI Releases <releases@wp-cli.org>" signing key; the key and fingerprint
# matched on keyserver.ubuntu.com and wp-cli/builds gh-pages/wp-cli.pgp
# (2026-12-07) and verify the v2.12.0, v3.0.0 and v3.0.1 .asc files
WPCLI_GPG_FPR='63AF7AA15067C05616FDDD88A3A2E8F226F0BC06'
FORCE_IPVFOUR='y' # curl/wget commands through script force IPv4
LOCALCENTMINMOD_MIRROR='https://parts.centminmod.com'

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

if [ ! -d "$CENTMINLOGDIR" ]; then
	mkdir -p "$CENTMINLOGDIR"
fi

if [ -f "/etc/centminmod/custom_config.inc" ]; then
  # default is at /etc/centminmod/custom_config.inc
  dos2unix -q "/etc/centminmod/custom_config.inc"
  . "/etc/centminmod/custom_config.inc"
fi

# no fallback to the php in the PATH above: the caller would not run that one
WPCLI_PHP=$WPCLI_CALLER_PHP
if [[ -n "$WPCLI_PHP" ]]; then
  # /usr/bin/wp starts with #!/usr/bin/env php: run it with the same php
  PATH="${WPCLI_PHP%/*}:$PATH"
fi

# functions
wpcli_msg() {
  echo "wp-cli: $*"
}

# cleared by wpcli_replace for EL6 curl 7.19, which has no --proto
WPCLI_CURL_PROTO='--proto =https --proto-redir =https'
wpcli_curl() {
  curl ${ipv_forceopt:+-$ipv_forceopt} -fsS $WPCLI_CURL_PROTO --connect-timeout 30 --max-time 300 --retry 2 "$@"
}

# 7.2.24 -> 70224, comparable with PHP_VERSION_ID
wpcli_verid() {
  local IFS=.
  set -- $1
  echo $(( 10#$1 * 10000 + 10#$2 * 100 + 10#$3 ))
}

# run WP-CLI file $2 with php $1 outside any WordPress site
wpcli_start() {
  (cd / && timeout 120 "$1" "$2" "${3:---info}" --allow-root) 2>&1
}

# is WP-CLI file $2 version $3 when php $1 runs it (PHP notices may add lines)
wpcli_is() {
  wpcli_start "$1" "$2" --version | grep -qxF "WP-CLI $3"
}

wpcli_release_key() {
cat <<'WPCLIKEY'
-----BEGIN PGP PUBLIC KEY BLOCK-----

mQENBFsQEBkBCADfGAhxQ71XaIk31SjD8dNH3uVNtPh/2SIIhYbObMvEG6uoMucP
t3jCsnkh/veKBkJ+HJ/XcARGoFYdaCZo5PTORBWOwHmeWPbu7aiAM4v3EKPc8wZP
jabtEejwZrRFlSlAu5YL25ldz5KNgvGOBdje9jUi2iovQ4lfjMEuH2sXhmDQPbDW
22Fb2xinvmlnyf5kJn9ADiWm6VEnaNvaL96TCC1iUrMJmYI0m29j2sVbKJIq8ZBO
CgtY4llPC7QskWw8VXEAq2WnQeZMVLqxOSoRDy/qUvw0RR+DfiXsrHjBxAH4uvHK
zUdnMl1Qbh2A/rfcsIaJubXg5pUXwF7TCvSPABEBAAG0JVdQLUNMSSBSZWxlYXNl
cyA8cmVsZWFzZXNAd3AtY2xpLm9yZz6JAU4EEwEIADgCGwMFCwkIBwIGFQgJCgsC
BBYCAwECHgECF4AWIQRjr3qhUGfAVhb93YijoujyJvC8BgUCWxAQ7AAKCRCjoujy
JvC8BmYTCACPEYQr89U/H/iQcI012UaOSLYLx+Qj9oA7p9gv2mZSBHNSijzhnizo
QBEg7q7BXF8B8UqL9ZhUWfG9PiR8kkFbBN1sIY0RM5cFltb3cJthVH4ZV8SUiGW6
zIOd8m5JXVnekmZyJFpufxDHms6F3Z2RNUbdZSp2Mj+5p/a4GtJhfGGpfYBbXOxG
gdx5dmipjlxfP5M3YL4QCJoySB+sY92de5b3S3tqmj7ldb/GRvN/7XjoMDwbRso6
jrhGtk8TjtAV0l/VdjebpI6zivrDLYDQq5vwi6hGPl7k88ElU47vaJiJX5yXaJ/k
LFQ3g8raFQq69nqcDjJLGds+Y+lAXrtzuQENBFsQEBkBCAC9ZUHiXbBLvCejMXKK
vFpKaVsovI6RBU8l0sC+00yvpP+TJmRXracnesTqHyTlhAUMhpbFvG0mBMBdROt5
IPRZ2S9JdJKZFVqO7Nop0elO8wUe6rsEHisUbEP49BcqDHGxfEnB/MubnJO1hHEH
1ftnZBEQW3jNagOTikki9675qF4ONvaSeCY9DkHa4lbau24SzePvtWuxYGsdX+Jf
ikFxq8N2ArPlSoVv/DKEbl5dgz1hYFJ9qBKoXSbaKk1TxZ4bA8nxcznZHS+8Lirv
tEjB8Z68Hz+pXIFJBbchC/FMatZC2hjFobedc4dT3nxf5iiH9XsHI5bqp3UEsPlx
8LP5ABEBAAGJATYEGAEIACACGwwWIQRjr3qhUGfAVhb93YijoujyJvC8BgUCWxAR
IQAKCRCjoujyJvC8BhGMCACkNhkshrOYDRoOwny8m1mI2nSIU0KnjEruaeAXrY2T
5VHNfLkTX3wD2HYO97r1CvUNBUWpmTwSicK0Z6TCDp4A9Oi+z5CA/5zBT/iydC6E
czNAPUehdLKka9Qs0vrVq22S0dDiA4xXZUvQpoo8VUKlvau9igF98mbd56U89s3L
gg7O72A/4x7rhDO0Q+U8SIBJtFmEHIcu6gHkooQW3d7opHKCjbnyqxDQ/iUY3b8o
n75TXnDJWbjCFTiTMyVTeyQfK0Us8FbJNXhMMagalRQu/sBH56S7Cg2OLciQB1B2
sLbhbfYDXYriI/OGVIPvCEIH6FX4+KiFy7RS+0JthI0R
=fQDM
-----END PGP PUBLIC KEY BLOCK-----
WPCLIKEY
}

# root's .bash_profile sources this file: download it with certificate checks
# into a temp file so a failed download never leaves a partial one. WP-CLI
# works without it, so a failure is only a warning
wpcli_completion() {
  local f="${WPCLIDIR}/wp-completion.bash" tmp
  if [[ -s "$f" ]]; then
    echo "$f [found]"
    return 0
  fi
  echo "$f not found, downloading it"
  # EL6 curl 7.19 has no --proto (as in wpcli_replace)
  curl --proto =https -V >/dev/null 2>&1 || WPCLI_CURL_PROTO=''
  if tmp=$(mktemp "$f.XXXXXX") && wpcli_curl -L -o "$tmp" https://raw.githubusercontent.com/wp-cli/wp-cli/main/utils/wp-completion.bash \
    && [[ -s "$tmp" ]] && chmod 0644 "$tmp" && mv -f "$tmp" "$f"; then
    echo "Download done."
    return 0
  fi
  rm -f "$tmp"
  echo "Warning: $f download failed: WP-CLI works without tab completion"
  return 1
}

# replace WPCLI_BIN with a WP-CLI release that passes every check under
# WPCLI_PHP. Returns 0: installed or already current; 2: not replaced, the
# current WP-CLI still starts; 1: no working WP-CLI. A failed check never
# touches WPCLI_BIN, and the candidate only replaces it by a rename.
wpcli_replace() (
  bin=$WPCLI_BIN
  php=$WPCLI_PHP
  work=''
  tmp=''
  trap 'rm -rf "$work" "$tmp"' EXIT
  trap 'exit 1' INT TERM HUP
  if [[ -L "$bin" ]]; then
    bin=$(readlink -f "$bin")
  fi
  keep() {
    wpcli_msg "$*"
    if [[ -f "$bin" && -n "$php" ]] && wpcli_start "$php" "$bin" >/dev/null; then
      wpcli_msg "keeping the current $bin: it starts with $php"
      exit 2
    elif [[ -f "$bin" ]]; then
      wpcli_msg "ERROR: the current $bin does not start with ${php:-php}"
    else
      wpcli_msg "ERROR: $bin is not installed"
    fi
    exit 1
  }
  [[ -n "$php" ]] || keep "no php in PATH ($PATH)"
  phpver=$("$php" -r 'echo PHP_VERSION_ID, " ", PHP_VERSION;' 2>/dev/null)
  [[ "$phpver" =~ ^([0-9]+)\ ([^ ]+)$ ]] || keep "cannot read the PHP version of $php"
  phpid=${BASH_REMATCH[1]}
  phpver=${BASH_REMATCH[2]}
  wpcli_msg "PHP: $php $phpver"
  if ! command -v gpgv >/dev/null 2>&1 || ! command -v gpg >/dev/null 2>&1; then
    # minimal EL10 images ship without gnupg2
    wpcli_msg "installing gnupg2 to check WP-CLI signatures"
    yum -q -y install gnupg2 >/dev/null 2>&1
  fi
  for c in curl gpg gpgv flock timeout; do
    command -v "$c" >/dev/null 2>&1 || keep "$c is not installed"
  done
  # EL6 curl 7.19 has no --proto: the GPG check below still rejects any
  # download that is not the signed release
  curl --proto =https -V >/dev/null 2>&1 || WPCLI_CURL_PROTO=''
  # EL6/EL7 GnuPG 2.0 has no --no-autostart (it does not start an agent to dearmor)
  gpg_noagent='--no-autostart'
  gpg --no-autostart --version >/dev/null 2>&1 || gpg_noagent=''
  exec 96>"$WPCLI_LOCK" || keep "cannot open $WPCLI_LOCK"
  flock -w 300 96 || keep "another WP-CLI update still holds $WPCLI_LOCK"

  ver=$WPCLI_VERSION
  if [[ -z "$ver" ]]; then
    ver=$(wpcli_curl -I -o /dev/null -w '%{redirect_url}' "$WPCLI_RELEASES/latest")
    ver=${ver##*/tag/v}
  fi
  [[ "$ver" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || keep "cannot find the latest WP-CLI release at $WPCLI_RELEASES/latest"
  if [[ -f "$bin" ]] && wpcli_is "$php" "$bin" "$ver"; then
    wpcli_msg "$bin is already WP-CLI $ver"
    exit 0
  fi

  work=$(mktemp -d "${TMPDIR:-/tmp}/wpcli-update.XXXXXX") || keep "cannot make a temporary directory"
  # WP-CLI 3.x needs PHP 7.2.24+, 2.x PHP 5.6+; a release manifest can raise it
  req=5.6.0
  if [[ "${ver%%.*}" -ge 3 ]]; then
    req=7.2.24
  fi
  if wpcli_curl -L -o "$work/manifest.json" "$WPCLI_RELEASES/download/v$ver/wp-cli-$ver.phar.manifest.json" 2>/dev/null; then
    m=$(sed -n 's/.*"requires_php"[[:space:]]*:[[:space:]]*"\([0-9]*\.[0-9]*\.[0-9]*\)".*/\1/p' "$work/manifest.json" | head -n1)
    if [[ -n "$m" && "$(wpcli_verid "$m")" -gt "$(wpcli_verid "$req")" ]]; then
      req=$m
    fi
  fi
  if [[ "$phpid" -lt "$(wpcli_verid "$req")" ]]; then
    keep "WP-CLI $ver needs PHP $req or newer, $php is PHP $phpver; set WPCLI_VERSION='2.12.0' in /etc/centminmod/custom_config.inc to use the last WP-CLI 2.x"
  fi

  mkdir -m 0700 "$work/gnupg" || keep "cannot make a temporary directory"
  wpcli_release_key | gpg --homedir "$work/gnupg" --batch $gpg_noagent --quiet --dearmor > "$work/wp-cli.gpg" 2>/dev/null || keep "cannot read the WP-CLI release key"
  tmp=$(mktemp "${bin%/*}/.wp-cli-update.XXXXXX") || keep "cannot make a temporary file in ${bin%/*}"
  src=''
  for base in "$WPCLI_RELEASES/download/v$ver" "$LOCALCENTMINMOD_MIRROR/centminmodparts/wp-cli"; do
    rm -f "$work/wp-cli.phar.asc"
    : > "$tmp"
    if ! wpcli_curl -L -o "$tmp" "$base/wp-cli-$ver.phar" || ! wpcli_curl -L -o "$work/wp-cli.phar.asc" "$base/wp-cli-$ver.phar.asc"; then
      wpcli_msg "cannot download WP-CLI $ver and its signature from $base"
      continue
    fi
    sig=$(gpgv --homedir "$work/gnupg" --keyring "$work/wp-cli.gpg" --status-fd 1 "$work/wp-cli.phar.asc" "$tmp" 2>/dev/null)
    if [[ "$?" -ne 0 || "$(awk '$2 == "VALIDSIG" {print $NF}' <<< "$sig")" != "$WPCLI_GPG_FPR" ]]; then
      wpcli_msg "rejected WP-CLI $ver from $base: no valid signature from key $WPCLI_GPG_FPR"
      continue
    fi
    src=$base
    break
  done
  [[ -n "$src" ]] || keep "no signed WP-CLI $ver download"

  if ! out=$(wpcli_start "$php" "$tmp") || ! wpcli_is "$php" "$tmp" "$ver"; then
    printf '%s\n' "$out" | tail -n 5
    keep "the signed WP-CLI $ver does not start with $php"
  fi
  if [[ -f "$bin" ]]; then
    chmod --reference="$bin" "$tmp" && chown --reference="$bin" "$tmp"
  else
    chmod 0700 "$tmp"
  fi || keep "cannot set the owner and mode of $tmp"
  mv -f "$tmp" "$bin" || keep "cannot move WP-CLI $ver to $bin"
  tmp=''
  wpcli_msg "installed WP-CLI $ver in $bin (signed by $WPCLI_GPG_FPR, from $src)"
)

# the download block menu 22 wp_updater scripts had before wpcli.sh cli-update
WPCLI_UPDATER_OLD='^rm -rf /usr/bin/wp$
^wget .*--no-check-certificate https://raw\.github(usercontent)?\.com/wp-cli/builds/gh-pages/phar/wp-cli\.phar -O /usr/bin/wp --tries=3$
^chmod 0700 /usr/bin/wp$
^/usr/bin/wp --info --allow-root$'
# its replacement: keep in step with the wp_updater template in inc/wpsetup.inc
WPCLI_UPDATER_NEW='/usr/local/src/centminmod/addons/wpcli.sh cli-update || echo "wp-cli update not applied (exit $?): keeping the current /usr/bin/wp"
if ! /usr/bin/wp --info --allow-root; then
  echo "skipping plugin updates: /usr/bin/wp does not start with $(command -v php)"
  exit 1
fi'

# print the updater $1 with the old download block replaced, or with
# mode=count, how many old blocks it has
wpcli_updater_awk() {
  # ENVIRON, not -v: awk -v would turn the \. in the patterns into .
  WPCLI_UPDATER_OLD="$WPCLI_UPDATER_OLD" WPCLI_UPDATER_NEW="$WPCLI_UPDATER_NEW" awk -v mode="${2:-}" '
    BEGIN { split(ENVIRON["WPCLI_UPDATER_OLD"], p, "\n"); new = ENVIRON["WPCLI_UPDATER_NEW"] }
    { l[NR] = $0 }
    END {
      for (i = 1; i <= NR; i++) {
        if (l[i] ~ p[1] && l[i + 1] ~ p[2] && l[i + 2] ~ p[3] && l[i + 3] ~ p[4]) {
          n++
          if (mode != "count") print new
          i += 3
        } else if (mode != "count") print l[i]
      }
      if (mode == "count") print n + 0
    }' "$1"
}

# read-only: which wp_updater scripts still have the old download block
wpcli_check_updaters() {
  local f n found=n
  for f in /root/tools/wp_updater_*.sh; do
    [[ -f "$f" ]] || continue
    found=y
    n=$(wpcli_updater_awk "$f" count)
    if [[ "$n" = 1 ]]; then
      echo "$f: old WP-CLI download, refresh with: $0 fix-updater $f"
    elif grep -q 'wpcli.sh cli-update' "$f"; then
      echo "$f: current (uses wpcli.sh cli-update)"
    elif grep -qE 'rm -rf? /usr/bin/wp|-O /usr/bin/wp' "$f"; then
      echo "$f: customised WP-CLI download: compare it with a new menu 22 site's updater and edit it by hand"
    else
      echo "$f: no WP-CLI download"
    fi
  done
  [[ "$found" = y ]] || echo "no /root/tools/wp_updater_*.sh scripts"
}

# replace the old download block in one wp_updater script, keeping a backup
wpcli_fix_updater() {
  local f=$1 n backup
  if [[ ! -f "$f" || "${f##*/}" != wp_updater_*.sh ]]; then
    echo "usage: $0 fix-updater /root/tools/wp_updater_<domain>.sh"
    return 1
  fi
  n=$(wpcli_updater_awk "$f" count)
  if [[ "$n" != 1 ]]; then
    echo "$f: left unchanged: found $n copies of the old 4-line WP-CLI download block (rm -rf /usr/bin/wp, wget, chmod, --info), not 1"
    return 1
  fi
  backup="$f.backup-$DT"
  cp -a "$f" "$backup" || return 1
  if ! wpcli_updater_awk "$f" > "$f.wpcli" || ! bash -n "$f.wpcli"; then
    rm -f "$f.wpcli"
    echo "$f: left unchanged: the refreshed script failed to build or failed bash -n"
    return 1
  fi
  cat "$f.wpcli" > "$f"
  rm -f "$f.wpcli"
  diff -u "$backup" "$f"
  echo "$f: refreshed, backup in $backup"
}

updatewpcli() {
  TOTALMEM_T=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
  TOTALMEM_SWAP=$(awk '/SwapFree/ {print $2}' /proc/meminfo)
  TOTALMEM_PHP=$(($TOTALMEM_T+$TOTALMEM_SWAP))
	if [ -f /usr/bin/wp ]; then

  WPALIASCHECK=$(grep 'allow-root' /root/.bashrc)
  if [[ "$(id -u)" -ne '0' ]]; then
    WPALIASCHECK=$(grep 'allow-root' $HOME/.bashrc)
  fi
  
  if [[ -z "$WPALIASCHECK" ]]; then
    echo "alias wp='wp --allow-root'" >> /root/.bashrc
    if [[ "$(id -u)" -ne '0' ]]; then
      echo "alias wp='wp --allow-root'" >> $HOME/.bashrc
    fi
  fi
  
  if [[ "$WPCLI_EXTRAPACKAGES" = [yY] && "$TOTALMEM_PHP" -gt '2000000' ]]; then
    echo "current memory_limit: $(php -r "echo ini_get('memory_limit').PHP_EOL;")"
    if [[ "$(wp package list --allow-root | grep -q 'eriktorsner\/wp-checksum'; echo $?)" -ne '0' ]]; then
      echo "-------------------------------------------------------------"
      echo "install wp-cli https://github.com/eriktorsner/wp-checksum"
      /usr/local/bin/php -d memory_limit=512M /usr/bin/wp package install eriktorsner/wp-checksum --allow-root
    fi
    if [[ "$(wp package list --allow-root | grep -q 'markri\/wp-sec'; echo $?)" -ne '0' ]]; then
      echo "-------------------------------------------------------------"
      echo "install wp-cli https://github.com/markri/wp-sec"
      /usr/local/bin/php -d memory_limit=512M /usr/bin/wp package install markri/wp-sec --allow-root
    fi
  fi
  echo "-------------------------------------------------------------"
  echo "update wp-cli packages"
  /usr/bin/wp package update --allow-root
  echo "-------------------------------------------------------------"

		echo "update wp-cli"
		wpcli_replace
		case $? in
			1) echo "Error: no working /usr/bin/wp, see the wp-cli: messages above"; return 1 ;;
			2) echo "wp-cli update not applied: the current /usr/bin/wp was kept" ;;
		esac
		/usr/bin/wp --info --allow-root
		echo ""
		echo "-------------------------------------------------------------"
		echo "wp-cli update completed"
		echo "Read http://wp-cli.org/ for full usage info"
		echo "-------------------------------------------------------------"
		echo
	fi	
}

installwpcli() {

mkdir -p $WPCLIDIR

if [ ! -f /usr/bin/git ]; then
	yum -q -y install git
fi

if [[ ! -f /usr/bin/wp ]]; then

echo ""
echo "/usr/bin/wp not found, installing WP-CLI......"
wpcli_replace
ERROR=$?
if [[ "$ERROR" != '0' ]]; then
	echo "Error: WP-CLI install failed, see the wp-cli: messages above. /usr/bin/wp was not created."
	exit 1
fi

echo ""
wpcli_completion

echo ""

WPCLICHECK=$(grep 'WP-CLI' /root/.bash_profile)
if [[ "$(id -u)" -ne '0' ]]; then
  WPCLICHECK=$(grep 'WP-CLI' $HOME/.bash_profile)
fi

# no source line for a completion file that failed to download
if [[ -z "$WPCLICHECK" && -s "${WPCLIDIR}/wp-completion.bash" ]]; then
	echo ""
	echo "" >> /root/.bash_profile
	#echo "# Composer scripts" >> /root/.bash_profile
	#echo "PATH=$HOME/.wp-cli/bin:$PATH" >> /root/.bash_profile
	#echo "" >> /root/.bash_profile
	echo "# WP-CLI completions" >> /root/.bash_profile
	echo "source ${WPCLIDIR}/wp-completion.bash" >> /root/.bash_profile
  if [[ "$(id -u)" -ne '0' ]]; then
    echo ""
    echo "" >> $HOME/.bash_profile
    echo "# WP-CLI completions" >> $HOME/.bash_profile
    echo "source ${WPCLIDIR}/wp-completion.bash" >> $HOME/.bash_profile
  fi
fi

WPALIASCHECK=$(grep 'allow-root' /root/.bashrc)
if [[ "$(id -u)" -ne '0' ]]; then
  WPALIASCHECK=$(grep 'allow-root' $HOME/.bashrc)
fi

if [[ -z "$WPALIASCHECK" ]]; then
  echo "alias wp='wp --allow-root'" >> /root/.bashrc
  if [[ "$(id -u)" -ne '0' ]]; then
    echo "alias wp='wp --allow-root'" >> $HOME/.bashrc
  fi
fi

if [[ "$(wp package list --allow-root | grep -q 'eriktorsner\/wp-checksum'; echo $?)" -ne '0' ]]; then
  echo "-------------------------------------------------------------"
  echo "install wp-cli https://github.com/eriktorsner/wp-checksum"
  /usr/bin/wp package install eriktorsner/wp-checksum --allow-root
fi
if [[ "$(wp package list --allow-root | grep -q 'markri\/wp-sec'; echo $?)" -ne '0' ]]; then
  echo "-------------------------------------------------------------"
  echo "install wp-cli https://github.com/markri/wp-sec"
  /usr/bin/wp package install markri/wp-sec --allow-root
fi
echo "-------------------------------------------------------------"
echo "update wp-cli packages"
/usr/bin/wp package update --allow-root
echo "-------------------------------------------------------------"
echo "wp-cli info"
/usr/bin/wp --info --allow-root
echo "-------------------------------------------------------------"

echo ""
echo "-------------------------------------------------------------"
echo "wp-cli install completed"
echo "Read http://wp-cli.org/ for full usage info"

echo ""
echo "-------------------------------------------------------------"
echo "Please log out of SSH session and log back in"
echo "You can then call wp-cli via command: wp"
echo "i.e. wp --info --allow-root"
echo "-------------------------------------------------------------"

fi

}

############################################################################

case "$1" in
install)
starttime=$(TZ=UTC date +%s.%N)
{
echo "installing..."
installwpcli
} 2>&1 | tee ${CENTMINLOGDIR}/centminmod_wpcli_install_${DT}.log
rc=${PIPESTATUS[0]}

endtime=$(TZ=UTC date +%s.%N)

INSTALLTIME=$(echo "scale=2;$endtime - $starttime"|bc )
echo "" >> ${CENTMINLOGDIR}/centminmod_wpcli_install_${DT}.log
echo "Total WPCLI Install Time: $INSTALLTIME seconds" >> ${CENTMINLOGDIR}/centminmod_wpcli_install_${DT}.log
;;
update)
ustarttime=$(TZ=UTC date +%s.%N)
{
echo "updating..."
updatewpcli
} 2>&1 | tee ${CENTMINLOGDIR}/centminmod_wpcli_update_${DT}.log
rc=${PIPESTATUS[0]}

uendtime=$(TZ=UTC date +%s.%N)

UINSTALLTIME=$(echo "scale=2;$uendtime - $ustarttime"|bc )
echo "" >> ${CENTMINLOGDIR}/centminmod_wpcli_update_${DT}.log
echo "Total WPCLI Upgrade Time: $UINSTALLTIME seconds" >> ${CENTMINLOGDIR}/centminmod_wpcli_update_${DT}.log
;;
cli-update)
# the WP-CLI binary only, for wp_updater scripts: exit 0 installed or
# current, 2 not replaced but the current wp starts, 1 no working wp
wpcli_replace
rc=$?
;;
check-updaters)
wpcli_check_updaters
rc=$?
;;
fix-updater)
wpcli_fix_updater "$2"
rc=$?
;;
*)
echo "$0 {install|update|cli-update|check-updaters|fix-updater /root/tools/wp_updater_<domain>.sh}"
;;
esac

exit "${rc:-0}"
