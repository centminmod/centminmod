#!/bin/bash
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
#########################################################
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"
#########################################################
# backup nginx binary and modules
# written by George Liu (eva2000) https://centminmod.com
#########################################################
# variables
#############
DT=$(date +"%d%m%y-%H%M%S")

DIR_TMP='/svr-setup'
CENTMINLOGDIR='/root/centminlogs'
SCRIPT_DIR=$(readlink -f $(dirname ${BASH_SOURCE[0]}))
CONFIGSCANBASE='/etc/centminmod'

NGINXBIN_BACKUPDIR='/home/backup-nginxbin'
NGINXBIN_VER=$(nginx -v 2>&1 | awk '{print $3}' | awk -F '/' '{print $2}')
NGINXBIN_COMPILER=$(nginx -V 2>&1 | awk '/built by/ {print $3}' | awk '{print tolower($0)}')
NGINXBIN_CRYPTO=$(nginx -V 2>&1 | awk '/built with/ {print $3"-"$4}' | awk '{print tolower($0)}')
NGINXBIN_CRYPTOBORINGSSL=$(nginx -V 2>&1 | awk '/built with/ {print $9}' | awk '{print tolower($0)}' | sed -e 's|)||g')
NGINXBIN_CRYPTOAWS_LC=$(nginx -V 2>&1 | awk '/built with/ {print $3"-"$4"-"$6"-"$7}' | awk '{print tolower($0)}' | sed -e 's|)||g')
NGINXBIN_PATH='/usr/local/sbin/nginx'
NGINXTOP_DIR='/usr/local/nginx'
NGINXBIN_MODULESDIR="$NGINXTOP_DIR/modules"
NGINXMODULE_INCLUDENAME='dynamic-modules.conf'
NGINXMODULE_INCLUDED_INCLUDENAME='dynamic-modules-includes.conf'
NGINXMODULE_INCLUDE="$NGINXTOP_DIR/conf/$NGINXMODULE_INCLUDENAME"
NGINXMODULE_INCLUDED_INCLUDE="$NGINXTOP_DIR/conf/$NGINXMODULE_INCLUDED_INCLUDENAME"

NGINXBIN_LIBS='/usr/local/nginx-dep/lib'
NGINXBIN_INCLUDES='/usr/local/nginx-dep/include'
#####################################################
if [[ ! -d "$NGINXBIN_BACKUPDIR" ]]; then
  mkdir -p "$NGINXBIN_BACKUPDIR"
fi

if [[ "$NGINXBIN_COMPILER" = 'gcc' ]]; then
  NGINXBIN_COMPILERNAME=$(nginx -V 2>&1 | awk '/built by/ {print $3"-"$4"-"$5}')
elif [[ "$NGINXBIN_COMPILER" = 'clang' ]]; then
  NGINXBIN_COMPILERNAME=$(nginx -V 2>&1 | awk '/built by/ {print $3"-"$4"-"$5}' | sed -e 's|(||g' -e 's|)||g' -e 's|\/|-|g')
fi

if [[ "$NGINXBIN_CRYPTOBORINGSSL" = 'boringssl' ]]; then
  NGINXBIN_CRYPTO='boringssl'
fi

if [[ "$(echo $NGINXBIN_CRYPTOAWS_LC | grep -o aws-lc)" = 'aws-lc' ]]; then
  NGINXBIN_CRYPTO='aws-lc'
fi

if [[ ! -f "$(which tree)" ]]; then
  yum -y -q install tree
fi

bin_backup() {
  verbose=$1
  DDT=$(date +"%d%m%y-%H%M%S")

  # check if nginx binary built with debug mode and lavel accordingly
  CHECK_NGINXDEBUG=$(nginx -V 2>&1 | grep -o 'with-debug')
  if [[ "$CHECK_NGINXDEBUG" = 'with-debug' ]]; then
    NGXDEBUG_LABEL='-debug'
  else
    NGXDEBUG_LABEL=""
  fi

  # check if nginx binary built with Cloudflare HPACK patch
  CHECK_NGINXHPACKBUILT=$(nginx -V 2>&1 | grep -o 'with-http_v2_hpack_enc')
  if [[ "$CHECK_NGINXHPACKBUILT" = 'with-http_v2_hpack_enc' ]]; then
    NGXHPACK_LABEL='-hpack'
  else
    NGXHPACK_LABEL=""
  fi

  # check if nginx binary built with Cloudflare zlib library
  CHECK_NGINXCFZLIBBUILT=$(nginx -V 2>&1 | grep -o 'zlib-cloudflare')
  if [[ "$CHECK_NGINXCFZLIBBUILT" = 'zlib-cloudflare' ]]; then
    NGXZLIB_LABEL='-cfzlib'
  else
    NGXZLIB_LABEL=""
  fi

  # check if nginx binary built with lto & fat-lto-objects
  CHECK_NGINXLTOBUILT=$(nginx -V 2>&1 | grep -o 'flto' | uniq)
  if [[ "$CHECK_NGINXLTOBUILT" = 'flto' ]]; then
    NGXLTO_LABEL='-lto'
    if [[ "$(nginx -V 2>&1 | grep -o 'ffat-lto-objects')" ]]; then
      NGXFATLTO_LABEL='-fat-lto'
    elif [[ "$(nginx -V 2>&1 | grep -o 'fno-fat-lto-objects')" ]]; then
      NGXFATLTO_LABEL='-no-fat-lto'
    fi
  else
    NGXLTO_LABEL=""
    NGXFATLTO_LABEL=""
  fi

  # check if nginx binary built with lto & fat-lto-objects
  CHECK_NGINX_PCRETWO_BUILT=$(ldd $(which nginx) | grep -w -o 'libpcre2-8' | uniq)
  if [[ "$CHECK_NGINX_PCRETWO_BUILT" = 'libpcre2-8' ]]; then
    NGX_PCRETWO_LABEL='-pcre2'
    PCRE_LIBRARY_PATHDIR=$(dirname $(ldd $(which nginx) | awk '/libpcre2-8/ {print $3}'))
    PCRE_LIBRARY_WILDCARD='libpcre2-8'
    LIBSATOMICOPS_LIBRARY_PATHDIR=$(dirname $(ldd $(which nginx) | awk '/libatomic/ {print $3}'))
    LIBSATOMICOPS_LIBRARY_WILDCARD='libatomic_ops'
  else
    NGX_PCRETWO_LABEL="-pcre"
    PCRE_LIBRARY_PATHDIR=$(dirname $(ldd $(which nginx) | awk '/libpcre/ {print $3}'))
    PCRE_LIBRARY_WILDCARD='libpcre'
    LIBSATOMICOPS_LIBRARY_PATHDIR=$(dirname $(ldd $(which nginx) | awk '/libatomic/ {print $3}'))
    LIBSATOMICOPS_LIBRARY_WILDCARD='libatomic_ops'
  fi

  # check if nginx binary built with jemalloc custom RPM
  CHECK_NGINX_CUSTOM_JEMALLOC_BUILT=$(ldd $(which nginx) | grep -w -o '/usr/local/nginx-dep/lib/libjemalloc.so.2' | uniq | grep -o 'libjemalloc')
  if [[ "$CHECK_NGINX_CUSTOM_JEMALLOC_BUILT" = 'libjemalloc' ]]; then
    NGX_JEMALLOC_LABEL='-je'
    JEMALLOC_LIBRARY_PATHDIR=$(dirname $(ldd $(which nginx) | awk '/libjemalloc/ {print $3}'))
    JEMALLOC_LIBRARY_WILDCARD='libjemalloc'
  fi
  # check if nginx binary built with mimalloc custom RPM
  CHECK_NGINX_CUSTOM_MIMALLOC_BUILT=$(ldd $(which nginx) | grep -w -o '/usr/local/nginx-dep/lib/libmimalloc.so.2' | uniq | grep -o 'libmimalloc')
  if [[ "$CHECK_NGINX_CUSTOM_MIMALLOC_BUILT" = 'libmimalloc' ]]; then
    NGX_MIMALLOC_LABEL='-mimalloc'
    MIMALLOC_LIBRARY_PATHDIR=$(dirname $(ldd $(which nginx) | awk '/libmimalloc/ {print $3}'))
    MIMALLOC_LIBRARY_WILDCARD='libmimalloc'
  fi
 
  backup_tag="${NGINXBIN_VER}-${NGINXBIN_COMPILERNAME}-${NGINXBIN_CRYPTO}-${DDT}${NGXDEBUG_LABEL}${NGXHPACK_LABEL}${NGXZLIB_LABEL}${NGXLTO_LABEL}${NGXFATLTO_LABEL}${NGX_PCRETWO_LABEL}${NGX_JEMALLOC_LABEL}${NGX_MIMALLOC_LABEL}"
  BIN_BACKUP_DIR="${NGINXBIN_BACKUPDIR}/${backup_tag}"
  # a name of its own, even for two backups in the same second
  [[ ! -e "$BIN_BACKUP_DIR" ]] || BIN_BACKUP_DIR="${BIN_BACKUP_DIR}-$$"
  echo "--------------------------------------------------------"
  echo "backup current Nginx binary and dynamic modules"
  echo "--------------------------------------------------------"
  echo "backup started..."
  # built under a temporary name and renamed only when complete, so a listed
  # backup is never a partial one
  if ! { mkdir -p "$NGINXBIN_BACKUPDIR" && mkdir "$BIN_BACKUP_DIR.partial"; }; then
    echo "ERROR: cannot create $BIN_BACKUP_DIR.partial"
    return 1
  fi
  if ! bin_backup_copy "$BIN_BACKUP_DIR.partial" "$2" || ! mv "$BIN_BACKUP_DIR.partial" "$BIN_BACKUP_DIR"; then
    echo "ERROR: backup failed, see the errors above; nothing was kept"
    rm -rf "$BIN_BACKUP_DIR.partial"
    return 1
  fi
  if [[ "$verbose" != 'quiet' ]]; then
    echo "--------------------------------------------------------"
    if [ -f "$(which tree 2>/dev/null)" ]; then
      tree -L 2 "$BIN_BACKUP_DIR"
    else
      ls -lah "$BIN_BACKUP_DIR"
    fi
  fi
  echo "backup finished..."
  echo "--------------------------------------------------------"
  echo "backup created at $BIN_BACKUP_DIR"
  echo "--------------------------------------------------------"
}

# Private library directories nginx and its dynamic modules load libraries
# from: the resolved directories of their ldd-listed libraries, outside the
# system ones (system libraries belong to their packages and are never backed
# up or restored), e.g. /usr/local/nginx-dep/lib or /opt/aws-lc-install/lib64.
# Fails when ldd fails or a library is not found.
nginx_private_libdirs() {
  local f out libs='' lib
  for f in "$NGINXBIN_PATH" "$NGINXBIN_MODULESDIR"/*.so; do
    [[ -f "$f" ]] || continue
    if ! out=$(ldd "$f" 2>&1); then
      echo "ERROR: ldd failed for $f" >&2
      return 1
    fi
    if grep -q '=> not found' <<< "$out"; then
      echo "ERROR: $f has libraries that are not found:" >&2
      grep '=> not found' <<< "$out" >&2
      return 1
    fi
    libs+=$(sed -n 's/^[[:space:]]*[^[:space:]]* => \(\/.*\) (0x[0-9a-fA-F]*)$/\1/p' <<< "$out")$'\n'
  done
  while IFS= read -r lib; do
    [[ -n "$lib" ]] && readlink -f -- "${lib%/*}"
  done <<< "$libs" | sort -u | grep -Ev '^/(usr/)?lib(64)?(/|$)'
  return 0
}

# Backup format 2: bin/nginx, modules/, the dynamic-modules confs, conf/nginx.conf
# (for recovery only, a restore does not change the live config), includes/
# (nginx-dep headers) and libdirs/N/ with libdirs/N.path naming the resolved
# directory each set of private libraries came from. $2 lists more library
# directories to keep (a restore's destinations). Returns 1 if anything failed.
bin_backup_copy() {
  local dir=$1 extra=$2 ok=y d n=0 dirs
  dirs=$(nginx_private_libdirs) || return 1
  dirs=$(printf '%s\n%s\n' "$dirs" "$extra" | grep -v '^$' | sort -u)
  mkdir -p "$dir/bin" "$dir/conf" "$dir/libdirs" || return 1
  cp -a "$NGINXBIN_PATH" "$dir/bin/nginx" || ok=n
  if [ -d "$NGINXBIN_MODULESDIR" ]; then
    mkdir "$dir/modules" && cp -a "$NGINXBIN_MODULESDIR/." "$dir/modules/" || ok=n
    # older .so.old dynamic modules are not part of the build
    # https://community.centminmod.com/posts/66124/
    find "$dir/modules" -type f -name "*.so.old" -delete
  fi
  for d in "$NGINXMODULE_INCLUDE" "$NGINXMODULE_INCLUDED_INCLUDE"; do
    [[ ! -f "$d" ]] || cp -a "$d" "$dir/" || ok=n
  done
  cp -a "$NGINXTOP_DIR/conf/nginx.conf" "$dir/conf/nginx.conf" || ok=n
  if [ -d "$NGINXBIN_INCLUDES" ]; then
    mkdir "$dir/includes" && cp -a "$NGINXBIN_INCLUDES/." "$dir/includes/" || ok=n
  fi
  while IFS= read -r d; do
    [[ -n "$d" && -d "$d" ]] || continue
    n=$((n + 1))
    { mkdir "$dir/libdirs/$n" && cp -a "$d/." "$dir/libdirs/$n/" && printf '%s\n' "$d" > "$dir/libdirs/$n.path"; } || ok=n
  done <<< "$dirs"
  [[ "$ok" = y ]] && echo 2 > "$dir/FORMAT"
}

bin_list() {
  if [ -d "${NGINXBIN_BACKUPDIR}" ]; then
    echo "--------------------------------------------------------"
    echo "Listing of available Nginx binary/module backups"
    echo "--------------------------------------------------------"
    find "${NGINXBIN_BACKUPDIR}" -mindepth 1 -maxdepth 1 -type d -printf "%T@ %Tc %p\n" | sort -n | awk '{print $NF}'
    echo "--------------------------------------------------------"
  fi
}

# An active NGINX_PQ_GROUPS line (ssl_ecdh_curve ... # centminmod-pq-groups),
# in nginx.conf or moved into another config file, was written for an nginx
# on the system OpenSSL 3.5+; an older or other-library binary can reject it.
# Refuse a restore until every active copy is gone, or when the config cannot
# be checked. acmetool's vhost backups are not loaded and are skipped.
pq_groups_restore_check() {
  local dir="$NGINXTOP_DIR/conf" hits rc
  if [[ ! -r "$dir/nginx.conf" ]]; then
    echo "ERROR: cannot read $dir/nginx.conf, restore refused"
    return 1
  fi
  hits=$(grep -rnI --exclude-dir=acmevhostbackup 'centminmod-pq-groups' "$dir" 2>/dev/null)
  rc=$?
  if [[ "$rc" -gt 1 ]]; then
    echo "ERROR: cannot scan $dir for NGINX_PQ_GROUPS lines, restore refused"
    return 1
  fi
  hits=$(printf '%s\n' "$hits" | grep -v -e '^$' -e '^[^:]*:[0-9]*:[[:space:]]*#')
  if [[ -n "$hits" ]]; then
    echo "ERROR: active '# centminmod-pq-groups' ssl_ecdh_curve line(s), which an older or"
    echo "non-OpenSSL nginx binary can reject:"
    printf '%s\n' "$hits" | cut -c1-200 | sed 's/^/  /'
    echo "Remove each whole line (or set NGINX_PQ_GROUPS='n' and run centmin.sh menu option 4"
    echo "for the one in nginx.conf), then restore."
    return 1
  fi
}

# Copy every file and symlink of tree SRC into DEST, each through a temp name
# and a rename: running nginx workers keep the library files they mapped, and
# files only in DEST are kept. Any failure, including in reading SRC, returns 1.
restore_tree() {
  local src=$1 dest=$2 rel lst rc=0
  [[ -d "$src" ]] || return 1
  lst=$(mktemp) || return 1
  if ( cd "$src" && find . -type d -print0 ) > "$lst"; then
    while IFS= read -r -d '' rel; do
      mkdir -p "$dest/$rel" || { rc=1; break; }
    done < "$lst"
  else
    rc=1
  fi
  if [[ "$rc" = 0 ]] && ( cd "$src" && find . \( -type f -o -type l \) -print0 ) > "$lst"; then
    while IFS= read -r -d '' rel; do
      cp -a "$src/$rel" "$dest/$rel.restore-tmp" && mv -f "$dest/$rel.restore-tmp" "$dest/$rel" || { rc=1; break; }
    done < "$lst"
  else
    rc=1
  fi
  rm -f "$lst"
  return "$rc"
}

# restore_tree_safe SRC DEST: refuse a destination that resolves to another
# directory or a system library directory, or that has a symlinked directory
# where SRC has a directory (writes would follow the link).
restore_tree_safe() {
  local src=$1 dest=$2 rel
  if [[ "$dest" != /* || "$dest" =~ ^/(usr/)?lib(64)?(/|$) ]]; then
    echo "ERROR: library path $dest is not a private directory"
    return 1
  fi
  if [[ -e "$dest" && "$(readlink -f -- "$dest")" != "$dest" ]]; then
    echo "ERROR: $dest now resolves to $(readlink -f -- "$dest")"
    return 1
  fi
  while IFS= read -r -d '' rel; do
    if [[ -L "$dest/$rel" ]]; then
      echo "ERROR: $dest/${rel#./} is a symlink"
      return 1
    fi
  done < <(cd "$src" && find . -mindepth 1 -type d -print0)
}

# Check a backup before anything is changed: an executable bin/nginx, and for
# format 2 a complete backup whose library destinations are safe to write.
bin_validate() {
  local b=$1 n
  if [[ ! -f "$b/bin/nginx" || ! -x "$b/bin/nginx" ]]; then
    echo "ERROR: $b has no executable bin/nginx"
    return 1
  fi
  [[ -f "$b/FORMAT" ]] || return 0
  if [[ "$(cat "$b/FORMAT")" != 2 || ! -f "$b/conf/nginx.conf" ]]; then
    echo "ERROR: $b is not a complete backup"
    return 1
  fi
  for n in "$b"/libdirs/*.path; do
    [[ -e "$n" ]] || continue
    if [[ ! -d "${n%.path}" ]]; then
      echo "ERROR: $b: ${n%.path} is missing"
      return 1
    fi
    restore_tree_safe "${n%.path}" "$(head -n1 "$n")" || return 1
  done
  if [[ -d "$b/includes" ]]; then
    restore_tree_safe "$b/includes" "$NGINXBIN_INCLUDES" || return 1
  fi
}

# Put the nginx build in backup directory $1 in place: private libraries and
# headers, then modules (a complete copy is swapped in for the old directory),
# the dynamic-modules confs and the binary. nginx.conf is not changed.
bin_apply() {
  local b=$1 n path old
  if [[ -f "$b/FORMAT" ]]; then
    for n in "$b"/libdirs/*.path; do
      [[ -f "$n" ]] || continue
      path=$(head -n1 "$n")
      echo "restoring libraries in $path"
      restore_tree "${n%.path}" "$path" || return 1
    done
  else
    echo "older backup format: libraries not restored (its libs/ mixes system and nginx-dep copies)"
  fi
  if [[ -d "$b/includes" && -n "$NGINXBIN_INCLUDES" ]]; then
    restore_tree "$b/includes" "$NGINXBIN_INCLUDES" || return 1
  fi
  if [[ -d "$b/modules" ]]; then
    rm -rf "$NGINXBIN_MODULESDIR.restore" && cp -a "$b/modules" "$NGINXBIN_MODULESDIR.restore" || return 1
    old="$NGINXBIN_MODULESDIR.old-$$-$RANDOM"
    if [[ -e "$NGINXBIN_MODULESDIR" ]]; then
      mv "$NGINXBIN_MODULESDIR" "$old" || return 1
    fi
    if ! mv "$NGINXBIN_MODULESDIR.restore" "$NGINXBIN_MODULESDIR"; then
      [[ ! -e "$old" ]] || mv "$old" "$NGINXBIN_MODULESDIR"
      return 1
    fi
    # the backups hold the old modules; running workers keep the files they mapped
    rm -rf "$old"
  fi
  for n in "$NGINXMODULE_INCLUDENAME:$NGINXMODULE_INCLUDE" "$NGINXMODULE_INCLUDED_INCLUDENAME:$NGINXMODULE_INCLUDED_INCLUDE"; do
    [[ -f "$b/${n%%:*}" ]] || continue
    cp -a "$b/${n%%:*}" "${n#*:}.restore-tmp" && mv -f "${n#*:}.restore-tmp" "${n#*:}" || return 1
  done
  cp -a "$b/bin/nginx" "$NGINXBIN_PATH.restore-tmp" && mv -f "$NGINXBIN_PATH.restore-tmp" "$NGINXBIN_PATH" || return 1
}

# After a restore from backup directory $1 that wrote an AWS-LC lib64: the
# prefix's headers and other files were not restored, so remove the
# source-build stamp and, for /opt/aws-lc-install, the aws-lc-custom RPM
# record. The next menu 4 then rebuilds or reinstalls AWS-LC instead of
# skipping it. A failure only warns.
awslc_restored() {
  local n path
  # bin_apply restores libraries only from a complete backup
  [[ -f "$1/FORMAT" ]] || return 0
  for n in "$1"/libdirs/*.path; do
    [[ -f "$n" ]] || continue
    path=$(head -n1 "$n")
    [[ "$path" = */aws-lc-install/lib64 ]] || continue
    rm -f "${path%/lib64}/.centminmod-aws-lc"
    if [[ "$path" = /opt/aws-lc-install/lib64 ]] && rpm -q --quiet aws-lc-custom 2>/dev/null; then
      echo "WARNING: AWS-LC libraries restored over the aws-lc-custom RPM: removing its package record (files stay); the next nginx upgrade reinstalls AWS-LC"
      rpm -e --justdb --nodeps --noscripts aws-lc-custom || echo "WARNING: could not remove the record: run rpm -e --justdb --nodeps aws-lc-custom"
    fi
  done
}

# nginx -t, then a restart; 0 once the master has the same set of worker
# processes two seconds apart (workers that fail to start keep exiting)
bin_check_restart() {
  local i pid w1 w2
  nginx -t || return 1
  service nginx restart || return 1
  for i in 1 2 3 4 5 6 7 8 9 10; do
    pid=$(cat "$NGINXTOP_DIR/logs/nginx.pid" 2>/dev/null)
    if [[ "$pid" =~ ^[0-9]+$ ]] && kill -0 "$pid" 2>/dev/null; then
      w1=$(ps -o pid=,args= --ppid "$pid" 2>/dev/null | awk '/worker process/ {print $1}')
      sleep 2
      w2=$(ps -o pid=,args= --ppid "$pid" 2>/dev/null | awk '/worker process/ {print $1}')
      [[ -n "$w1" && "$w1" = "$w2" ]] && return 0
    else
      sleep 1
    fi
  done
  return 1
}

bin_restore() {
    local pre
    if [ "$1" ]; then
      backup_path="$1"
    fi
    echo "--------------------------------------------------------"
    echo "Restore Nginx binary/module from backups"
    echo "--------------------------------------------------------"
    if [ ! -d "$backup_path" ]; then
      bin_list
      echo
      echo "--------------------------------------------------------"
      read -ep "Enter full path of backup to restore: " backup_path
      echo
      echo "You entered $backup_path"
      echo
      if [ -f "$(which tree 2>/dev/null)" ]; then
        tree -L 2 "$backup_path"
      else
        ls -lah "$backup_path"
      fi
      echo
      read -ep "Is this correct ? [y/n] " is_correct
      echo
    elif [[ -d "$backup_path" ]]; then
      is_correct='y'
    fi # unattended
    [[ "$is_correct" = [yY] ]] || return 0
    if [[ ! -d "$backup_path" ]] || ! bin_validate "$backup_path"; then
      echo "ERROR: restore refused, nothing was changed"
      echo "--------------------------------------------------------"
      return 1
    fi
    if ! pq_groups_restore_check; then
      echo "--------------------------------------------------------"
      return 1
    fi
    # a complete backup of the current build first, to go back to on failure,
    # including the library directories this restore writes to
    if ! bin_backup quiet "$(cat "$backup_path"/libdirs/*.path 2>/dev/null)"; then
      echo "ERROR: could not back up the current build, restore refused"
      echo "--------------------------------------------------------"
      return 1
    fi
    pre=$BIN_BACKUP_DIR
    echo
    echo "restoring from $backup_path ..."
    if bin_apply "$backup_path" && bin_check_restart; then
      awslc_restored "$backup_path"
      echo "--------------------------------------------------------"
      echo "Restored Nginx binary/modules from"
      echo "$backup_path"
      echo "--------------------------------------------------------"
      return 0
    fi
    echo "--------------------------------------------------------"
    echo "ERROR: restore failed or nginx does not start with it; putting back $pre"
    if bin_apply "$pre" && bin_check_restart; then
      echo "the previous build is back in place and running"
    else
      echo "ERROR: could not put the previous build back: restore it by hand from $pre"
    fi
    echo "--------------------------------------------------------"
    return 1
}

#########################################################
case $1 in
  backup )
    bin_backup
    ;;
  list )
    bin_list
    ;;
  restore )
    bin_restore "$2"
    ;;
  pattern )
    ;;
  pattern )
    ;;
  * )
    echo
    echo "$0 {backup|list|restore}"
    ;;
esac
exit
