#!/bin/bash
###########################################################
# php-libs-versionlock.sh
#
# Centmin Mod compiles PHP from source, so the RPM database does not
# know which shared libraries PHP was linked against. When a non-base
# repo (EPEL, Remi etc) ships an update that changes a library soname,
# a plain dnf update removes the old .so file and php-fpm fails on its
# next restart or reboot. Example: EPEL 9 libavif 0.11.1 -> 1.1.1
# replaced libavif.so.15 with libavif.so.16.
#
# This script versionlocks the non-base (not from the OS vendor)
# packages owning the libraries php-fpm, php and PHP extensions link
# against, plus their sibling subpackages (-devel etc) so dnf updates
# leave them alone. centmin.sh menu option 5 runs 'update' before
# rebuilding PHP and 'lock' after a successful rebuild.
#
# EL8+ only: EPEL and Remi EL7 repos are frozen, so EL7 has nothing
# to lock and only 'check' does anything there.
#
# usage:
#   php-libs-versionlock.sh lock    lock the currently installed versions
#   php-libs-versionlock.sh unlock  remove this script's locks
#   php-libs-versionlock.sh update  update this script's locked packages
#   php-libs-versionlock.sh status  show locked packages with held updates
#   php-libs-versionlock.sh check   report missing PHP shared libraries
#   php-libs-versionlock.sh list    show the packages that would be locked
#   php-libs-versionlock.sh notice PACKAGE...
#                                   say what updates these version locked
#                                   packages (centmin.sh exit update notice)
###########################################################
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
export LC_ALL=en_US.UTF-8
LOCK_BEGIN='# centminmod php-libs-versionlock begin'
LOCK_END='# centminmod php-libs-versionlock end'
LOCK_CONF='/etc/dnf/plugins/versionlock.conf'
LOCK_MUTEX='/var/lock/centminmod-php-libs-versionlock.lock'
PHP_BINARIES='/usr/local/sbin/php-fpm /usr/local/bin/php'
# PHP extensions whose libraries other menu options version lock
# (imagick.so: ImageMagick locks managed by centmin.sh menu option 15)
SKIP_EXTENSIONS='imagick.so'

lock_file() {
  local f
  if [[ -f "$LOCK_CONF" ]]; then
    f=$(awk -F= '/^[[:space:]]*locklist[[:space:]]*=/ {gsub(/[[:space:]]/, "", $2); print $2; exit}' "$LOCK_CONF" 2>/dev/null) || return $?
  fi
  echo "${f:-/etc/dnf/plugins/versionlock.list}"
}

ensure_plugin() {
  if [[ ! -f "$LOCK_CONF" ]]; then
    dnf -y -q --disablerepo=mariadb install python3-dnf-plugin-versionlock >/dev/null 2>&1
  fi
  [[ -f "$LOCK_CONF" ]]
}

php_targets() {
  local f extdir installed
  for f in $PHP_BINARIES; do
    if [[ -x "$f" ]]; then
      echo "$f"
      installed=y
    fi
  done
  if [[ -x /usr/local/bin/php-config ]]; then
    extdir=$(/usr/local/bin/php-config --extension-dir 2>/dev/null) || return $?
  elif [[ "$installed" == y ]]; then
    echo "error: installed PHP has no executable php-config; cannot discover its extensions" >&2
    return 127
  fi
  if [[ -d "$extdir" ]]; then
    for f in "$extdir"/*.so; do
      [[ -f "$f" ]] || continue
      [[ " $SKIP_EXTENSIONS " = *" ${f##*/} "* ]] && continue
      echo "$f"
    done
  fi
  # PHP-FPM slots (centmin-cli.sh phpslot): every registered slot links its own libraries
  local reg xy
  for reg in /etc/centminmod/php-slots/[0-9][0-9].conf; do
    [[ -f "$reg" ]] || continue
    xy=$(awk -F= '$1 == "SLOT" {print $2}' "$reg")
    [[ "$xy" =~ ^[0-9]{2}$ ]] || continue
    for f in "/usr/local/php$xy/sbin/php-fpm" "/usr/local/php$xy/bin/php"; do
      [[ -x "$f" ]] && echo "$f"
    done
    # as for the primary: a lock set without this slot's extensions would be incomplete
    extdir=$("/usr/local/php$xy/bin/php-config" --extension-dir 2>/dev/null) || {
      echo "error: PHP slot $xy has no working php-config; cannot discover its extensions" >&2
      return 127
    }
    for f in "$extdir"/*.so; do
      [[ -f "$f" ]] || continue
      [[ " $SKIP_EXTENSIONS " = *" ${f##*/} "* ]] && continue
      echo "$f"
    done
  done
}

php_libs() {
  (
    set -o pipefail
    local f targets dependencies
    targets=$(php_targets) || exit $?
    for f in $targets; do
      dependencies=$(ldd "$f" 2>/dev/null) || exit $?
      awk '$2 == "=>" && $3 ~ /^\// {print $3}' <<< "$dependencies" || exit $?
    done | sort -u
  )
}

# Custom-built libraries and locally created repo files need not belong to RPMs.
# Other RPM query failures must not look like a successful empty discovery.
rpm_file_record() {
  local records status
  records=$(rpm -qf --qf "$1" "$2" 2>/dev/null)
  status=$?
  if [[ "$status" -ne 0 ]]; then
    [[ "$records" == "file $2 is not owned by any package" ]] && return 0
    return "$status"
  fi
  printf '%s\n' "$records"
}

# DNF versionlock delete drops comments, so retain exact ownership separately.
# Without a ledger or markers, existing entries remain foreign: their owner is unknown.
owned_entries() {
  local lf ledger
  lf=$(lock_file) || return $?
  [[ -f "$lf" ]] || return 0
  ledger="${lf}.centminmod-php-libs-owned"
  [[ -f "$ledger" ]] || ledger=/dev/null
  awk -v b="$LOCK_BEGIN" -v e="$LOCK_END" '
    FILENAME == ARGV[1] {if (NF) owned[$0] = 1; next}
    $0 == b {s = 1; next} $0 == e {s = 0; next}
    NF && !/^#/ && (s || ($0 in owned)) {print}
  ' "$ledger" "$lf"
}

# lock list entries owned by other menu options or the user
other_locks() {
  local lf owned
  lf=$(lock_file) || return $?
  [[ -f "$lf" ]] || return 0
  owned=$(owned_entries) || return $?
  awk -v b="$LOCK_BEGIN" -v e="$LOCK_END" '
    FILENAME == ARGV[1] {if (NF) owned[$0] = 1; next}
    $0 == b {s = 1; next} $0 == e {s = 0; next}
    !s && NF && !/^#/ && !($0 in owned) {print}
  ' <(printf '%s\n' "$owned") "$lf"
}

# lock entries are name-epoch:version-release.*
entry_name() {
  sed -E 's/-[0-9]+:[^:]+$//'
}

block_names() {
  local status
  local -a read_status
  owned_entries | entry_name | sort -u
  read_status=("${PIPESTATUS[@]}")
  for status in "${read_status[@]}"; do
    [[ "$status" -eq 0 ]] || return "$status"
  done
}

# the installed named packages plus installed non-base packages built from
# the same source rpms; siblings other menu options or the user lock are left out.
# An update can pull in a new subpackage: EPEL libaom-devel 3.13.3+ requires
# aom, which requires its exact libaom version, so an unlocked aom fails yum
# update once libaom is held. Named packages no longer installed are dropped.
with_siblings() {
  (
    set -o pipefail
    local installed_records foreign installed srpms siblings
    [[ $# -eq 0 ]] && exit 0
    installed_records=$(rpm -qa --qf '%{SOURCERPM}\t%{NAME}\n') || exit $?
    foreign=$(other_locks | awk '!/^!/' | entry_name) || exit $?
    installed=$(awk -F'\t' '
      FILENAME == ARGV[1] {if (NF) n[$0] = 1; next}
      ($2 in n) {print $2}
    ' <(printf '%s\n' "$@") <(printf '%s\n' "$installed_records") | sort -u) || exit $?
    # gpg-pubkey and other packages without a source rpm report (none)
    srpms=$(awk -F'\t' '
      FILENAME == ARGV[1] {if (NF) n[$0] = 1; next}
      ($2 in n) && $1 != "(none)" {print $1}
    ' <(printf '%s\n' "$installed") <(printf '%s\n' "$installed_records")) || exit $?
    siblings=$(awk -F'\t' '
      FILENAME == ARGV[1] {if (NF) n[$0] = 1; next}
      FILENAME == ARGV[2] {if (NF) s[$0] = 1; next}
      FILENAME == ARGV[3] {if (NF) f[$0] = 1; next}
      ($1 in s) && !($2 in n) && !($2 in f) {print $2}
    ' <(printf '%s\n' "$installed") <(printf '%s\n' "$srpms") <(printf '%s\n' "$foreign") <(printf '%s\n' "$installed_records") | sort -u) || exit $?
    # Same origin policy as lock: a sibling installed from a local rpm file
    # stays unlocked until a repo update replaces it.
    if [[ -n "$siblings" ]]; then
      siblings=$(non_base $siblings) || exit $?
    fi
    printf '%s\n' $installed $siblings | sort -u
  )
}

# name<tab>lock entry: the version locks other menu options or the user hold
# on installed packages built from the same source rpm as a named package,
# including the named package itself. dnf cannot update the named package
# while such a sibling stays pinned: EPEL aom requires its exact libaom.
foreign_family_locks() {
  (
    set -o pipefail
    local foreign installed_records
    [[ $# -eq 0 ]] && exit 0
    # A foreign exclusion forbids one version; it does not pin the package.
    foreign=$(other_locks | awk '!/^!/') || exit $?
    [[ -z "$foreign" ]] && exit 0
    installed_records=$(rpm -qa --qf '%{SOURCERPM}\t%{NAME}\n') || exit $?
    awk -F'\t' '
      FILENAME == ARGV[1] {if (NF) n[$0] = 1; next}
      FILENAME == ARGV[2] {if (NF) {name = $0; sub(/-[0-9]+:[^:]+$/, "", name); entry[$0] = name}; next}
      $1 == "(none)" {next}
      ($2 in n) {named[$1 SUBSEP $2] = 1}
      {srpms[$2] = srpms[$2] SUBSEP $1}
      END {
        for (k in named) {
          split(k, nk, SUBSEP)
          for (e in entry) if (index(srpms[entry[e]] SUBSEP, SUBSEP nk[1] SUBSEP)) print nk[2] "\t" e
        }
      }
    ' <(printf '%s\n' "$@") <(printf '%s\n' "$foreign") <(printf '%s\n' "$installed_records") | sort -u
  )
}

# foreign_family_locks for status and notice, which do not adopt: the unmarked
# entries $1 that the next menu 5 run adopts are not foreign
unadopted_family_locks() {
  local stranded=$1 blocked
  shift
  blocked=$(foreign_family_locks "$@") || return $?
  awk -F'\t' 'FILENAME == ARGV[1] {if (NF) s[$0] = 1; next} NF && !($2 in s)' \
    <(printf '%s\n' "$stranded") <(printf '%s\n' "$blocked")
}

# $1: foreign_family_locks output
report_family_locks() {
  local entries
  entries=$(cut -f2 <<< "$1" | sort -u)
  echo "warning: centmin.sh menu 5 cannot update $(cut -f1 <<< "$1" | sort -u | xargs): packages built from the same source rpm have version locks menu 5 does not own:"
  sed 's/^/  /' <<< "$entries"
  echo "  dnf can only update them together. Unless you added these locks on purpose, remove them and rerun centmin.sh menu 5:"
  echo "  dnf versionlock delete$(awk '{printf " \047%s\047", $0}' <<< "$entries")"
}

# repo ids from repo files shipped by the OS vendor (baseos, appstream, crb
# etc) plus pseudo repos for the OS install and local rpm installs.
# Vendor of individual packages is unreliable (AlmaLinux 8 base packages
# carry vendor CloudLinux), so classify by the repo a package came from.
# The OS installer (anaconda) records its install source as anaconda and the
# install media's other repos by their .treeinfo variant names, so cloud and
# DVD images record AppStream packages (python3-libselinux etc) as AppStream.
base_repos() {
  (
    set -o pipefail
    local osvendor owner vendor f
    osvendor=$(rpm_file_record '%{VENDOR}\n' /etc/redhat-release) || exit $?
    osvendor=${osvendor%%$'\n'*}
    printf '%s\n' anaconda AppStream BaseOS System @System commandline @commandline
    for f in /etc/yum.repos.d/*.repo; do
      [[ -f "$f" ]] || continue
      owner=$(rpm_file_record '%{NAME}\t%{VENDOR}' "$f") || exit $?
      # AlmaLinux ships EPEL's release package in its extras repo with its own
      # vendor until EPEL's build replaces it: EPEL repos are never base.
      case "${owner%%$'\t'*}" in
        epel-release|epel-next-release) continue ;;
      esac
      vendor=${owner#*$'\t'}
      if [[ "${f##*/}" = 'redhat.repo' ]] || [[ -n "$osvendor" && "$vendor" = "$osvendor" ]]; then
        awk -F'[][]' '/^\[/ {print $2}' "$f" || exit $?
      fi
    done | sort -u
  )
}

# name<tab>repo id each installed package was installed from
from_repo() {
  [[ $# -eq 0 ]] && return 0
  dnf -q --disablerepo='*' repoquery --installed --qf '%{name}\t%{from_repo}' "$@" 2>/dev/null
}

# comma list of the configured repo ids the named packages were installed
# from: remi is disabled by default, so dnf would not see its updates otherwise
source_repos() {
  (
    set -o pipefail
    local records ids
    records=$(from_repo "$@") || exit $?
    ids=$(awk -F'[][]' '/^\[/ {print $2}' /etc/yum.repos.d/*.repo) || exit $?
    awk -F'\t' '
      FILENAME == ARGV[1] {if (NF) r[$1] = 1; next}
      ($2 in r) && $2 != "mariadb" && !seen[$2]++ {print $2}
    ' <(printf '%s\n' "$ids") <(printf '%s\n' "$records") | paste -sd, -
  )
}

# the named installed packages that came from non-base repos (non_base): not
# the OS vendor's, the OS install or local rpm files (Centmin Mod's *-custom
# packages); or the named installed packages that came only from those
# (base_origin). A name installed more than once with mixed origins is non-base;
# one with any record of unknown origin is never base.
repo_origin() {
  (
    set -o pipefail
    local want=$1 repo_records repos
    shift
    [[ $# -eq 0 ]] && exit 0
    repo_records=$(from_repo "$@") || exit $?
    repos=$(base_repos) || exit $?
    awk -F'\t' -v want="$want" '
      FILENAME == ARGV[1] {if (NF) r[$1] = 1; next}
      $2 == "" {if (NF) unknown[$1] = 1; next}
      ($2 in r) {base[$1] = 1; next}
      {other[$1] = 1}
      END {
        if (want == "base") {for (n in base) if (!(n in other) && !(n in unknown)) print n}
        else for (n in other) print n
      }
    ' <(printf '%s\n' "$repos") <(printf '%s\n' "$repo_records") | sort -u
  )
}

non_base() {
  repo_origin non-base "$@"
}

base_origin() {
  repo_origin base "$@"
}

# installed packages owning PHP's libraries plus their sibling subpackages
# built from the same source rpm (-devel etc), from any repo
linked_packages() {
  (
    set -o pipefail
    local libs lib srpms installed_records
    libs=$(php_libs) || exit $?
    [[ -z "$libs" ]] && exit 0
    srpms=$(for lib in $libs; do rpm_file_record '%{SOURCERPM}\n' "$lib" || exit $?; done | sort -u) || exit $?
    installed_records=$(rpm -qa --qf '%{SOURCERPM}\t%{NAME}\n') || exit $?
    awk -F'\t' 'FILENAME == ARGV[1] {if (NF) s[$1] = 1; next} ($1 in s) {print $2}' <(printf '%s\n' "$srpms") <(printf '%s\n' "$installed_records") | sort -u
  )
}

# the linked packages from non-base repos. Local rpm installs (Centmin Mod's
# *-custom packages) are skipped.
# PostgreSQL server packages are too, a database server must keep getting updates
candidate_packages() {
  (
    set -o pipefail
    local names
    names=$(linked_packages) || exit $?
    [[ -z "$names" ]] && exit 0
    non_base $names | awk '!/^postgresql[0-9]/'
  )
}

# candidate packages minus packages already locked outside this script's block
collect_packages() {
  (
    set -o pipefail
    local names foreign
    names=$(candidate_packages) || exit $?
    [[ -z "$names" ]] && exit 0
    # A foreign exclusion forbids one version; it does not pin the package.
    foreign=$(other_locks | awk '!/^!/' | entry_name) || exit $?
    awk 'FILENAME == ARGV[1] {if (NF) foreign[$0] = 1; next} !($0 in foreign)' \
      <(printf '%s\n' "$foreign") <(printf '%s\n' "$names")
  )
}

# Before the ledger existed, a 'dnf versionlock delete' (menu 15 ImageMagick,
# menu 11 MariaDB, ffmpeg nasm) rewrote the lock list without comments and
# dropped this script's markers, leaving its entries as foreign bare lines that
# menu 5 never updated again. Until the ledger exists, treat as ours the bare
# entries that pin the installed version of a package PHP links against, except
# entries in a dnf '# Added lock' group (user or other menu option pins) and
# packages other menu options lock on purpose. Install media AppStream/BaseOS
# packages are adopted too: older versions of this script classified them as
# non-base and locked them; adopting them lets lock and update remove those
# locks. Other OS vendor packages were never locked by this script.
adoptable_entries() {
  (
    set -o pipefail
    local lf linked records names media installed entries entry
    lf=$(lock_file) || exit $?
    [[ -f "$lf" && ! -e "${lf}.centminmod-php-libs-owned" ]] || exit 0
    linked=$(linked_packages) || exit $?
    [[ -z "$linked" ]] && exit 0
    names=$(non_base $linked) || exit $?
    records=$(from_repo $linked) || exit $?
    media=$(awk -F'\t' '$2 == "AppStream" || $2 == "BaseOS" {print $1}' <<< "$records") || exit $?
    names=$(printf '%s\n' $names $media | sort -u) || exit $?
    [[ -z "$names" ]] && exit 0
    installed=$(rpm -q --qf '%{NAME}-%{EPOCHNUM}:%{VERSION}-%{RELEASE}.*\n' $names) || exit $?
    entries=$(awk -v b="$LOCK_BEGIN" -v e="$LOCK_END" '
      FILENAME == ARGV[1] {if (NF) installed[$0] = 1; next}
      $0 == b {s = 1; next} $0 == e {s = 0; next}
      s {next}
      !NF {added = 0; next}
      /^#/ {added = ($0 ~ /^# Added lock/); next}
      !added && ($0 in installed)
    ' <(printf '%s\n' "$installed") "$lf") || exit $?
    while read -r entry; do
      [[ -n "$entry" ]] || continue
      case "$(entry_name <<< "$entry")" in
        libc-client|uw-imap-devel|ImageMagick*|LibRaw*|nasm|MariaDB*|galera*) continue ;;
      esac
      echo "$entry"
    done <<< "$entries"
  )
}

adopt_stranded() {
  local lf entries
  lf=$(lock_file) || return $?
  entries=$(adoptable_entries) || return $?
  [[ -n "$entries" ]] || return 0
  printf '%s\n' "$entries" > "${lf}.centminmod-php-libs-owned" || return $?
  echo "php-libs-versionlock: adopted unmarked locks: $(entry_name <<< "$entries" | xargs)"
}

write_block() {
  local lf ledger tmp records pending status generated foreign
  lf=$(lock_file) || return $?
  ledger="${lf}.centminmod-php-libs-owned"
  [[ -e "$lf" ]] || touch "$lf" || return $?
  # Replace the symlink target, preserving the configured locklist symlink.
  lf=$(readlink -f -- "$lf") || return $?
  tmp=$(mktemp "${lf}.XXXXXX") || return $?
  records=$(mktemp "${ledger}.XXXXXX") || { status=$?; rm -f -- "$tmp"; return "$status"; }
  pending=$(mktemp "${ledger}.XXXXXX") || { status=$?; rm -f -- "$tmp" "$records"; return "$status"; }
  (
    cp --preserve=all -- "$lf" "$tmp" || exit $?
    if [[ -f "$ledger" ]]; then
      cp --preserve=all -- "$ledger" "$records" || exit $?
      cp --preserve=all -- "$ledger" "$pending" || exit $?
    fi
    : > "$records" || exit $?
    owned_entries > "$pending" || exit $?
    awk -v b="$LOCK_BEGIN" -v e="$LOCK_END" '
      FILENAME == ARGV[1] {if (NF) owned[$0] = 1; next}
      $0 == b {s = 1; next} $0 == e {s = 0; next}
      !s && !($0 in owned) {print}
    ' "$pending" "$lf" > "$tmp" || exit $?
    if [[ $# -gt 0 ]]; then
      generated=$(rpm -q --qf '%{NAME}-%{EPOCHNUM}:%{VERSION}-%{RELEASE}.*\n' "$@") || exit $?
      foreign=$(other_locks) || exit $?
      # A saved update name may now share an exact NEVRA with a user's pin.
      # Leave that foreign record in place and do not claim its ownership.
      awk 'FILENAME == ARGV[1] {if (NF) foreign[$0] = 1; next} NF && !($0 in foreign)' \
        <(printf '%s\n' "$foreign") <(printf '%s\n' "$generated") > "$records" || exit $?
      {
        echo "$LOCK_BEGIN" &&
        echo "# $(date -u +%F' '%T) UTC packages linked by source compiled PHP, centmin.sh menu 5 updates them" &&
        cat "$records" &&
        echo "$LOCK_END"
      } >> "$tmp" || exit $?
    fi
    # Publish old+new ownership first so either locklist generation survives
    # an interrupted commit. A retry intersects this ledger with live entries.
    cat "$records" >> "$pending" || exit $?
    mv -f -- "$pending" "$ledger" || exit $?
    mv -f -- "$tmp" "$lf" || exit $?
    mv -f -- "$records" "$ledger"
  )
  status=$?
  rm -f -- "$tmp" "$records" "$pending"
  return "$status"
}

do_lock() {
  local pkgs
  ensure_plugin || { echo "error: python3-dnf-plugin-versionlock not installed, PHP libraries not locked" >&2; return 1; }
  do_check lock >/dev/null || return $?
  adopt_stranded || return $?
  pkgs=$(collect_packages) || return $?
  write_block $pkgs || return $?
  echo "php-libs-versionlock: locked $(echo $pkgs | wc -w) packages in $(lock_file)"
  [[ -n "$pkgs" ]] && echo "  $(echo $pkgs)"
  return 0
}

do_unlock() {
  adopt_stranded || return $?
  write_block || return $?
  echo "php-libs-versionlock: removed locks from $(lock_file)"
}

# Use DNF's own interpreter and effective configuration (including custom
# pluginconfpath settings). Its plugin reader merges directories in order.
dnf_plugin_paths() {
  local executable interpreter expected
  local -a python_command
  executable=$(command -v dnf) || return $?
  IFS= read -r interpreter < "$executable" || return $?
  interpreter=${interpreter#\#!}
  read -r -a python_command <<< "$interpreter"
  [[ "${python_command[0]}" == /* && -x "${python_command[0]}" ]] || { echo "error: cannot determine DNF's Python interpreter" >&2; return 1; }
  expected=$(lock_file) || return $?
  "${python_command[@]}" -c '
import dnf, os, sys
class VersionlockConfig(dnf.Plugin):
    name = "versionlock"
base = dnf.Base()
base.conf.read()
config = VersionlockConfig.read_config(base.conf)
if not config.has_section("main") or not config.has_option("main", "locklist"):
    sys.exit("error: DNF has no configured versionlock locklist")
active = config.get("main", "locklist")
if not active or os.path.realpath(active) != os.path.realpath(sys.argv[1]):
    sys.exit("error: DNF uses a different versionlock locklist; PHP libraries were not updated")
print(",".join(base.conf.pluginconfpath))
' "$expected"
}

do_update() {
  (
    local names vendor pgsql locked gone repos paths foreign overlay lock_status blocked pending status=0
    adopt_stranded || exit $?
    names=$(block_names) || exit $?
    [[ -z "$names" ]] && exit 0
    # Same origin policy as lock: OS vendor packages that older versions of
    # this script locked are unlocked and left to yum update.
    vendor=$(base_origin $names) || exit $?
    # a database server must keep getting security updates, never lock it
    pgsql=$(awk '/^postgresql[0-9]/' <<< "$names")
    vendor=$(awk '!/^postgresql[0-9]/' <<< "$vendor")
    [[ -n "$vendor" ]] && echo "php-libs-versionlock: unlocking OS vendor or local rpm packages: $(echo $vendor)"
    [[ -n "$pgsql" ]] && echo "php-libs-versionlock: unlocking PostgreSQL packages so they get updates: $(echo $pgsql)"
    vendor=$(printf '%s\n' $vendor $pgsql)
    if [[ -n "$vendor" ]]; then
      names=$(awk 'FILENAME == ARGV[1] {if (NF) v[$0] = 1; next} NF && !($0 in v)' <(printf '%s\n' $vendor) <(printf '%s\n' $names)) || exit $?
    fi
    names=$(with_siblings $names) || exit $?
    # never a bare dnf update: with no package names it updates the whole system
    if [[ -z "$names" ]]; then
      [[ -n "$vendor" ]] && { write_block || exit $?; }
      exit 0
    fi
    # A family with a foreign-pinned sibling stays locked at its installed
    # versions; updating the rest would fail dnf's best candidate check.
    pending=$names
    blocked=$(foreign_family_locks $names) || exit $?
    if [[ -n "$blocked" ]]; then
      report_family_locks "$blocked" >&2
      pending=$(awk -F'\t' 'FILENAME == ARGV[1] {h[$1] = 1; next} NF && !($0 in h)' <(printf '%s\n' "$blocked") <(printf '%s\n' $names)) || exit $?
      if [[ -z "$pending" ]]; then
        write_block $names || exit $?
        exit 0
      fi
    fi
    repos=$(source_repos $pending) || exit $?
    paths=$(dnf_plugin_paths) || exit $?
    foreign=$(other_locks) || exit $?
    overlay=$(mktemp -d) || exit $?
    trap 'rm -rf -- "$overlay"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    printf '%s\n' "$foreign" > "$overlay/locks.list" || exit $?
    printf '%s\n' '[main]' "locklist=$overlay/locks.list" > "$overlay/versionlock.conf" || exit $?
    # Establish recoverable ownership and check publication before updating.
    # The global pins remain active even if this process or DNF is killed.
    write_block $names || exit $?
    echo "dnf -y --refresh${repos:+ --enablerepo=$repos} update $(echo $pending)"
    # Only this invocation bypasses our own pins. Foreign pins/exclusions and
    # every other plugin's effective settings remain in force. --refresh: repo
    # metadata can be up to 48h old; an unreachable repo is skipped, not fatal.
    dnf -y --refresh --setopt=skip_if_unavailable=True --disablerepo=mariadb ${repos:+"--enablerepo=$repos"} "--setopt=pluginconfpath=${paths:+$paths,}$overlay" update $pending || status=$?
    # Keep the saved names protected even if PHP rebuilding aborts. A partial
    # update is locked at its installed versions rather than rolled back.
    # Subpackages the update pulled in are locked with their siblings.
    # Warn, not fail: on 141.00beta01 a failed update makes menu 5 skip the
    # post-build lock, the other step that would lock a new sibling.
    if ! locked=$(with_siblings $names); then
      echo "warning: could not check for new sibling packages to lock, locking $(echo $names)" >&2
      echo "warning: if yum update then fails on a held library, run: bash $0 lock" >&2
      locked=$names
    elif [[ -z "$locked" ]]; then
      # An obsoleting update replaced every saved package: fail closed and
      # keep the pre-update locks instead of removing them all.
      echo "error: no locked PHP library package is installed after dnf update; locks left unchanged" >&2
      echo "  check what replaced them, then rerun centmin.sh menu 5 to rebuild PHP and lock its libraries" >&2
      [[ "$status" -ne 0 ]] && exit "$status"
      exit 1
    else
      gone=$(awk 'FILENAME == ARGV[1] {if (NF) l[$0] = 1; next} NF && !($0 in l)' <(printf '%s\n' $locked) <(printf '%s\n' $names)) || gone=
      # Not fatal: a successful PHP rebuild's lock step locks any replacement
      # PHP links against; on 141.00beta01 failing here would skip that step.
      [[ -n "$gone" ]] && echo "warning: dnf update removed $(echo $gone), their locks are dropped; check what replaced them" >&2
    fi
    write_block $locked || {
      lock_status=$?
      echo "error: failed to restore PHP library version locks after dnf update" >&2
      [[ "$status" -ne 0 ]] && exit "$status"
      exit "$lock_status"
    }
    exit "$status"
  )
}

sonames() {
  (
    set -o pipefail
    awk 'match($0, /^[^ (]+\.so[^ (]*/) {print substr($0, RSTART, RLENGTH)}' | sort -u
  )
}

do_status() {
  local names stranded vendor blocked repos name newver gone updates old_provides new_provides old_sonames new_sonames installed rc updatable=
  names=$(block_names) || return $?
  stranded=$(adoptable_entries) || return $?
  if [[ -n "$stranded" ]]; then
    echo "php-libs-versionlock: unmarked locks the next menu 5 run adopts: $(entry_name <<< "$stranded" | xargs)"
    names=$(printf '%s\n' $names $(entry_name <<< "$stranded") | sort -u)
  fi
  vendor=$(base_origin $names) || return $?
  if [[ -n "$vendor" ]]; then
    echo "php-libs-versionlock: OS vendor or local rpm package locks the next menu 5 run removes: $(echo $vendor)"
    echo "  to remove them now without rebuilding PHP, run: bash $0 lock"
    names=$(awk 'FILENAME == ARGV[1] {if (NF) v[$0] = 1; next} NF && !($0 in v)' <(printf '%s\n' $vendor) <(printf '%s\n' $names)) || return $?
  fi
  if [[ -z "$names" ]]; then
    [[ -z "$vendor" ]] && echo "php-libs-versionlock: no PHP library locks in $(lock_file)"
    return 0
  fi
  echo "php-libs-versionlock: $(echo $names | wc -w) locked packages: $(echo $names)"
  blocked=$(unadopted_family_locks "$stranded" $names) || return $?
  [[ -n "$blocked" ]] && report_family_locks "$blocked"
  repos=$(source_repos $names) || return $?
  # check-update exits 100 when it lists updates and 0 when there are none;
  # list updates exits 1 for both no updates and a real failure
  updates=$(dnf -q check-update --refresh --setopt=skip_if_unavailable=True --disableplugin=versionlock --disablerepo=mariadb ${repos:+"--enablerepo=$repos"} $names 2>/dev/null) || {
    rc=$?
    [[ "$rc" -eq 100 ]] || return "$rc"
  }
  # one line per package: remi and remi-safe can both list the same update
  updates=$(awk 'NF == 3 && $2 ~ /^[0-9]/ && !seen[$1]++ {print $1, $2}' <<< "$updates") || return $?
  while read -r name newver; do
    [[ -n "$name" ]] || continue
    name=${name%.*}
    old_provides=$(rpm -q --provides "$name") || return $?
    new_provides=$(dnf -q repoquery --disableplugin=versionlock --disablerepo=mariadb ${repos:+"--enablerepo=$repos"} --provides "${name}-${newver}" 2>/dev/null) || return $?
    old_sonames=$(sonames <<< "$old_provides") || return $?
    new_sonames=$(sonames <<< "$new_provides") || return $?
    gone=$(comm -23 <(printf '%s\n' "$old_sonames") <(printf '%s\n' "$new_sonames")) || return $?
    gone=${gone//$'\n'/ }
    installed=$(rpm -q --qf '%{VERSION}-%{RELEASE}' "$name") || return $?
    if [[ -n "$gone" ]]; then
      echo "  held: $name $installed -> $newver SONAME CHANGE removes: $gone"
    else
      echo "  held: $name $installed -> $newver"
    fi
    # menu 5 skips a family that a foreign lock holds (warned above)
    [[ $'\n'"$(cut -f1 <<< "$blocked")"$'\n' = *$'\n'"$name"$'\n'* ]] || updatable=y
  done <<< "$updates"
  [[ -n "$updatable" ]] && echo "  run centmin.sh menu option 5 to update held packages and rebuild PHP against them"
  return 0
}

# cpcheck's update notice (centmin.sh menu 24 and exit): $@ are packages with
# updates that the yum update it prints leaves alone. Says which ones menu 5
# updates (this script's locks, including unmarked ones the next run adopts),
# which families a lock outside this script keeps menu 5 from updating, and
# which are locked by something else.
do_notice() {
  local held owned stranded blocked menu5 other
  [[ $# -eq 0 ]] && return 0
  held=$(printf '%s\n' "$@" | sort -u) || return $?
  owned=$(block_names) || return $?
  stranded=$(adoptable_entries) || return $?
  owned=$(awk 'FILENAME == ARGV[1] {if (NF) h[$0] = 1; next} ($0 in h) && !seen[$0]++' \
    <(printf '%s\n' "$held") <(printf '%s\n' "$owned"; entry_name <<< "$stranded")) || return $?
  blocked=$(unadopted_family_locks "$stranded" $owned) || return $?
  menu5=$(awk -F'\t' 'FILENAME == ARGV[1] {if (NF) b[$1] = 1; next} NF && !($0 in b)' \
    <(printf '%s\n' "$blocked") <(printf '%s\n' "$owned")) || return $?
  # the foreign locks report_family_locks names are not listed again
  other=$(awk 'FILENAME == ARGV[1] {if (NF) t[$0] = 1; next} NF && !($0 in t)' \
    <(printf '%s\n' "$owned"; cut -f2 <<< "$blocked" | entry_name) <(printf '%s\n' "$held")) || return $?
  if [[ -n "$menu5" ]]; then
    echo "  run centmin.sh menu option 5 to update these version locked libraries"
    echo "  and rebuild PHP against them, yum update leaves them alone:"
    echo "    $(echo $menu5)"
  fi
  if [[ -n "$blocked" ]]; then
    [[ -n "$menu5" ]] && echo
    report_family_locks "$blocked" | sed 's/^/  /'
  fi
  if [[ -n "$other" ]]; then
    [[ -n "$menu5$blocked" ]] && echo
    echo "  version locked outside centmin.sh menu 5, yum update leaves them alone:"
    echo "    $(echo $other)"
    if grep -qxE 'libc-client|uw-imap-devel' <<< "$other"; then
      if [[ "$(rpm -E '%{rhel}' 2>/dev/null)" = 7 ]]; then
        echo "  Centmin Mod locks libc-client and uw-imap-devel on purpose for the PHP imap extension"
      else
        # installers before 2026-12-08 pinned them on EL8/EL9; menu 5 owns them now
        echo "  older Centmin Mod installs lock libc-client and uw-imap-devel for the PHP imap"
        echo "  extension. For centmin.sh menu 5 to lock and update them instead, run:"
        echo "    dnf versionlock delete libc-client uw-imap-devel"
      fi
    fi
  fi
  return 0
}

do_check() {
  local f missing targets dependencies
  targets=$(php_targets) || return $?
  missing=$(
    set -o pipefail
    for f in $targets; do
      dependencies=$(ldd "$f" 2>/dev/null) || exit $?
      awk -v f="$f" '$2 == "=>" && $3 == "not" {print "  " f ": " $1}' <<< "$dependencies" || exit $?
    done | sort -u
  ) || return $?
  if [[ -n "$missing" ]]; then
    if [[ "$1" == lock ]]; then
      echo "warning: some PHP shared libraries are missing, locking the rest" >&2
      return 0
    fi
    echo "WARNING: PHP shared libraries are missing:"
    echo "$missing"
    echo "  php-fpm will fail on its next restart or server reboot"
    echo "  rebuild PHP via centmin.sh menu option 5"
    return 1
  fi
  echo "php-libs-versionlock: all PHP shared libraries found"
  return 0
}

do_list() {
  local pkgs repo_records installed
  pkgs=$(collect_packages) || return $?
  [[ -z "$pkgs" ]] && { echo "no non-base packages linked by PHP"; return 0; }
  repo_records=$(from_repo $pkgs) || return $?
  while IFS=$'\t' read -r name repo; do
    [[ -n "$name" ]] || continue
    installed=$(rpm -q --qf '%{VERSION}-%{RELEASE}' "$name") || return $?
    printf '%-32s %-36s %s\n' "$name" "$installed" "$repo"
  done <<< "$repo_records"
}

# Never lock the replaced locklist inode: hold one stable inode for the whole
# read/discovery/DNF/publication invocation, including inherited DNF children.
mutate() {
  (
    umask 077
    exec 9>>"$LOCK_MUTEX" || exit $?
    # bounded: a hung run must not stall menu 5 forever
    flock -x -w 600 9 || { status=$?; echo "error: could not lock $LOCK_MUTEX within 600s" >&2; exit "$status"; }
    "$@"
  )
}

# notice also runs on EL7: with no dnf lock list there, every package is foreign
if [[ "$1" != 'check' && "$1" != 'notice' ]]; then
  el_version=$(rpm -E '%{rhel}' 2>/dev/null) || exit $?
  [[ "$el_version" =~ ^[0-9]+$ ]] || { echo "error: cannot determine the EL version" >&2; exit 1; }
  if [[ "$el_version" -lt 8 ]]; then
    echo "php-libs-versionlock: EL7 repos are frozen, nothing to lock"
    exit 0
  fi
fi

case "$1" in
  lock) mutate do_lock ;;
  unlock) mutate do_unlock ;;
  update) mutate do_update ;;
  status) do_status ;;
  check) do_check ;;
  list) do_list ;;
  notice) shift; do_notice "$@" ;;
  *) echo "usage: $0 {lock|unlock|update|status|check|list|notice}"; exit 1 ;;
esac
