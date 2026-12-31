# Service guards for the startup maintenance fixes in cpcheck(). They honour an
# admin's `systemctl disable` / `systemctl disable --now` so a deliberately
# disabled service is never resurrected or bounced by a centmin.sh launch.

# true when systemd is running and the unit is disabled, masked or not present
cmservice_disabled() {
  local unit="$1" state
  [[ -d /run/systemd/system ]] || return 1
  state=$(systemctl is-enabled "$unit" 2>/dev/null)
  [[ -z "$state" || "$state" = 'disabled' || "$state" = 'not-found' || "$state" = masked* ]]
}

# run a service action unless cmservice_disabled. Keeps SysV init script
# semantics (e.g. nginx configtest before stop) when /etc/init.d/<unit> exists,
# otherwise uses systemctl. Falls back to plain `service` without systemd.
cmservice_if_enabled() {
  local unit="$1" action="${2:-restart}"
  if [[ -d /run/systemd/system ]] && [[ "$unit" = 'mysql' || "$unit" = 'mysqld' ]]; then
    unit='mariadb'
  fi
  if cmservice_disabled "$unit"; then
    echo "$unit service is disabled, masked or not installed, skipping $action"
    return 0
  fi
  if [[ -x "/etc/init.d/$unit" ]] || [[ ! -d /run/systemd/system ]]; then
    service "$unit" "$action"
  else
    systemctl "$action" "$unit"
  fi
}

# one-shot boot-symlink repair: re-enable a RUNNING unit that is disabled, at
# most once per host (marker in /etc/centminmod). Once the marker exists a
# disabled unit is treated as the admin's `systemctl disable` and left alone.
cmservice_enable_once() {
  local unit="$1" marker="${CONFIGSCANBASE:-/etc/centminmod}/.${1}-boot-enable-checked"
  [[ -d /run/systemd/system && ! -f "$marker" ]] || return 0
  if [[ "$(systemctl is-enabled "$unit" 2>/dev/null)" = 'disabled' && "$(systemctl is-active "$unit" 2>/dev/null)" = 'active' ]]; then
    systemctl enable "$unit" >/dev/null 2>&1
  fi
  mkdir -p "${marker%/*}" 2>/dev/null
  touch "$marker" 2>/dev/null
}

# EL9+ moved the service(8) wrapper out of initscripts into initscripts-service,
# which minimal/cloud images do not ship. Centmin Mod routines and the ngx*/fpm*
# shortcuts call service, so without it nginx upgrades and memcached reinstalls
# silently skip their restarts
service_wrapper_install() {
  if [[ "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ ! -x /usr/sbin/service ]]; then
    echo "Installing initscripts-service for the service command..."
    yum${CACHESKIP} -q -y install initscripts-service
  fi
}

csf_el10_dependencies_install() {
  if [[ "$CENTOS_TEN" -eq '10' ]]; then
      local silent="$1"
      # EL10 moved nft_compat/xt_conntrack/xt_multiport into kernel-modules-extra,
      # which base installs do not ship - CSF's iptables-nft shim needs them.
      # Check the module index (what actually matters) rather than rpm state so
      # elrepo/custom kernels with the modules built in never trigger an install
      local moddep="/lib/modules/$(uname -r)/modules.dep"
      if [[ ! -f "$moddep" ]]; then
          return  # fail open: cannot determine module availability
      fi
      # EL10 ships modules xz-compressed (.ko.xz), hence the (\.xz)? - the
      # colon anchors to the module's own entry in modules.dep
      if grep -qE "nft_compat\.ko(\.xz)?:" "$moddep" && grep -qE "xt_conntrack\.ko(\.xz)?:" "$moddep" && grep -qE "xt_multiport\.ko(\.xz)?:" "$moddep"; then
          return  # modules available for the running kernel
      fi
      # Pin to the running kernel so an older kernel gets fixed, not just the newest
      local kmpkg="kernel-modules-extra-$(uname -r)"
      if [ "$silent" != "silent" ]; then
          echo "Installing $kmpkg for AlmaLinux 10..."
          yum${CACHESKIP} -y install "$kmpkg"
      else
          yum${CACHESKIP} -q -y install "$kmpkg"
      fi
  fi
}

# Add perl-DBD-MySQL to yum.conf exclude after MariaDB installation
# Prevents AppStream OS update conflicts (e.g., AlmaLinux 9.6→9.7)
perldbiexclude() {
    local silent="$1"
    if [[ -f "${SCRIPT_DIR}/inc/perl_mysql_utils.inc" ]]; then
        source "${SCRIPT_DIR}/inc/perl_mysql_utils.inc"
        manage_perl_dbd_mysql_exclude add "$silent"
    fi
}

update_ius_repo() {
    local repo_file="/etc/yum.repos.d/ius.repo"
    local old_domain="repo.ius.io"
    local new_domain="vault.ius.io"
    local silent=0
    
    # Check for silent argument
    [[ "$1" == "silent" ]] && silent=1
    
    # Internal print function
    _print() {
        [[ $silent -eq 0 ]] && echo "$@"
    }
    
    # Check if file exists
    if [[ ! -f "$repo_file" ]]; then
        _print "Error: $repo_file not found"
        return 1
    fi
    
    # Create backup
    cp "$repo_file" "${repo_file}.bak.$(date +%Y%m%d_%H%M%S)"
    
    # Fix repo.ius.io to vault.ius.io AND change /7/ to /el7/
    if grep -q "$old_domain" "$repo_file"; then
        sed -i "s|${old_domain}/7|${new_domain}/el7|g" "$repo_file"
        _print "Updated repo.ius.io to vault.ius.io with el7 path"
    # Fix vault.ius.io/7 to vault.ius.io/el7 if already partially migrated
    elif grep -q "vault.ius.io/7" "$repo_file"; then
        sed -i "s|vault.ius.io/7|vault.ius.io/el7|g" "$repo_file"
        _print "Fixed vault path from /7/ to /el7/"
    else
        _print "Repository already updated or not IUS format"
        return 0
    fi
    
    # Verify replacement
    if grep -q "vault.ius.io/el7" "$repo_file"; then
        yum-config-manager --disable ius >/dev/null 2>&1
        yum -q clean all
        _print "Successfully updated $repo_file (backup created)"
        return 0
    else
        _print "Error: Update failed"
        return 1
    fi
}

disable_nginx_ocsp() {
  if [ -f "${SCRIPT_DIR}/tools/disable-ocsp.sh" ] && grep -rE "ssl_stapling on|ssl_stapling_verify on" /usr/local/nginx/conf/conf.d/ >/dev/null 2>&1; then
      "${SCRIPT_DIR}/tools/disable-ocsp.sh" >/dev/null 2>&1
  fi
}

fix_nginx_logrotate_el9() {
  if [[ "$CENTOS_TEN" -eq '10' || "$CENTOS_NINE" -eq '9' ]]; then
    if [[ ! -f /etc/systemd/system/logrotate.service.d/centminmod.conf ]] || ! grep -q '/home/nginx/domains' /etc/systemd/system/logrotate.service.d/centminmod.conf; then
      mkdir -p /etc/systemd/system/logrotate.service.d/

cat > /etc/systemd/system/logrotate.service.d/centminmod.conf << 'EOF'
[Service]
ReadWritePaths=/usr/local/nginx/logs
ReadWritePaths=/home/nginx/domains
EOF

      systemctl daemon-reload >/dev/null 2>&1
      systemctl restart logrotate >/dev/null 2>&1
    fi
  fi
}

fix_nginx_logrotate_domain_su() {
  if [ -f /etc/logrotate.d/nginx ]; then
    if grep -q '/home/nginx/domains' /etc/logrotate.d/nginx && ! grep -q 'su nginx nginx' /etc/logrotate.d/nginx; then
      NGINX_LOGROTATE_DOMAIN_SU_FIXNEEDED=1
    fi
  fi
}

fix_nginx_logrotate_domain_create() {
  if [ -f /etc/logrotate.d/nginx ]; then
    if grep -q '/home/nginx/domains' /etc/logrotate.d/nginx \
       && grep -q 'su nginx nginx' /etc/logrotate.d/nginx \
       && ! grep -qE 'create[[:space:]]+[0-9]{3,4}[[:space:]]+nginx[[:space:]]+nginx' /etc/logrotate.d/nginx; then
      NGINX_LOGROTATE_DOMAIN_CREATE_FIXNEEDED=1
    fi
  fi
}

opendkim_check_enabled() {
  if [[ "$CENTOS_TEN" -eq '10' || "$CENTOS_NINE" -eq '9' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_SEVEN" -eq '7' ]]; then
    if [ -d /etc/opendkim/keys ]; then
      if [[ -f "$(find /etc/opendkim/keys -name "default")" && "$(systemctl is-enabled opendkim)" = 'disabled' ]] && [[ "$(rpm -qa opendkim | grep opendkim >/dev/null 2>&1; echo $?)" = '0' ]]; then
        if [[ "$(systemctl is-active opendkim)" = 'active' ]]; then
          systemctl enable opendkim >/dev/null 2>&1
        elif [[ "$(systemctl is-active opendkim)" = 'inactive' ]]; then
          systemctl enable opendkim >/dev/null 2>&1
          systemctl start opendkim >/dev/null 2>&1
        fi
      fi
    fi
  fi
}

switch_nginx_uid() {
    local current_uid
    local current_gid
    current_uid=$(id -u nginx)
    current_gid=$(id -g nginx)
    if [[ "$current_uid" -eq 956 && "$current_gid" -eq 956 && -f "${SCRIPT_DIR}/tools/switch_nginx_uid.sh" ]]; then
        "${SCRIPT_DIR}/tools/switch_nginx_uid.sh -uf 956 -gf 956 -ut 1068 -gt 1068" >/dev/null 2>&1
    fi
}

fix_cve_2024_6387_openssh() {
  # https://access.redhat.com/security/cve/cve-2024-6387
  if [[ ! "$(grep '^LoginGraceTime' /etc/ssh/sshd_config)" && "$(grep '^#LoginGraceTime' /etc/ssh/sshd_config)" ]]; then
    sed -i 's|^#LoginGraceTime .*|LoginGraceTime 0|' /etc/ssh/sshd_config
    sed -i 's|^LoginGraceTime .*|LoginGraceTime 0|' /etc/ssh/sshd_config
    systemctl restart sshd >/dev/null 2>&1
  fi
}

update_centos7_eol_repos() {
  if [[ "$CENTOS_SEVEN" -eq '7' && ! "$(grep 'vault.centos.org' /etc/yum.repos.d/CentOS-Base.repo)" && -f "${SCRIPT_DIR}/tools/update-el7-repo.sh" ]]; then
    "${SCRIPT_DIR}/tools/update-el7-repo.sh"
  fi
}

# Define the configuration lines to check
CIPHERS_LINE="Ciphers aes128-ctr,aes192-ctr,aes256-ctr,aes128-gcm@openssh.com,aes256-gcm@openssh.com"
MACS_LINE="MACs umac-64@openssh.com,umac-128@openssh.com,hmac-sha2-256,hmac-sha2-512"

fix_rsync_backport_redirect() {
  # cloudflare non-http to https redirect fix for EL8/EL9
  if [[ "$ALMALINUX_EIGHT" -eq '8' || "$ALMALINUX_NINE" -eq '9' || "$RSYNC_BACKPORT_REPO" = [yY] ]] && [ -f /etc/yum.repos.d/almalinux-backports-rsync.repo ]; then
    if [[ "$(cat /etc/yum.repos.d/almalinux-backports-rsync.repo | grep -o '301 Moved' | uniq)" = '301 Moved' ]]; then
      curl -sL https://repo.almalinux.org/backports/almalinux-backports-rsync.repo --output /etc/yum.repos.d/almalinux-backports-rsync.repo
      yum -q -y update rsync
    fi
  fi
}

# Function to check if the configuration lines exist in the file
check_sshd_config() {
    local file=$1
    local ciphers_line="$CIPHERS_LINE"
    local macs_line="$MACS_LINE"

    if grep -q "$ciphers_line" "$file" && grep -q "$macs_line" "$file"; then
        return 0
    else
        return 1
    fi
}

# MariaDB 11.4+ RPMs drop /usr/bin/mysqladmin and /usr/bin/mysql, so logrotate
# files written before an upgrade skip FLUSH LOGS; switch them to mariadb names
mariadb_logrotate_clientfix() {
  if [[ ! -x /usr/bin/mysqladmin && -x /usr/bin/mariadb-admin ]]; then
    for lrf in /etc/logrotate.d/mysql /etc/logrotate.d/mysql-slowlog; do
      if [ -f "$lrf" ] && grep -qE '/usr/bin/mysql(admin)? ' "$lrf"; then
        sed -i -e 's|/usr/bin/mysqladmin |/usr/bin/mariadb-admin |g' -e 's|/usr/bin/mysql |/usr/bin/mariadb |g' "$lrf"
      fi
    done
  fi
}

apply_terrapin_fix() {
    # Files to check
    SSH_CONFIG_CIPHERS="/etc/ssh/ssh_config"
    SSHD_CONFIG_CIPHERS="/etc/ssh/sshd_config"

    # Check if the system is CentOS 7 (EL7)
    if [[ "$CENTOS_SEVEN" -eq '7' && -f "${SCRIPT_DIR}/tools/terrapin-openssh-el7-fix.sh" ]]; then
        # Check if the specific Cipher/MACs settings already exist in the configuration files
        if check_sshd_config "$SSH_CONFIG_CIPHERS" && check_sshd_config "$SSHD_CONFIG_CIPHERS"; then
            return 0
        else
            # Run the terrapin-openssh-el7-fix.sh script
            "${SCRIPT_DIR}/tools/terrapin-openssh-el7-fix.sh" -s
        fi
    fi
}

apply_iconv_fix() {
  if [ "$(iconv -l | grep -E 'CN-?EXT')" ]; then
    # Run the iconv-fixes.sh script
    "${SCRIPT_DIR}/tools/iconv-fixes.sh" -s
  fi
}

fix_mount_loop_sh() {
    # https://community.centminmod.com/threads/mount-loop-service-special-device-tmpfs-does-not-exist.24652/#post-98927
    FILE="/usr/local/bin/mount-loop.sh"
    
    # First pattern
    INCORRECT_MOUNT1="mount -o rw,noexec,nodev,nosuid tmpfs /tmp"
    CORRECT_MOUNT1="mount -t tmpfs -o rw,noexec,nodev,nosuid tmpfs /tmp"

    # Second pattern
    INCORRECT_MOUNT2="mount -o loop,rw,noexec,nosuid /home/usertmp_donotdelete /tmp"
    CORRECT_MOUNT2="mount -t ext4 -o loop,rw,noexec,nodev,nosuid /home/usertmp_donotdelete /tmp"

    if [ -f "$FILE" ]; then
        # Check and correct the first pattern
        if grep -qF -- "$INCORRECT_MOUNT1" "$FILE"; then
            # echo "Incorrect mount command found (first pattern). Correcting it now..."
            sed -i "s|${INCORRECT_MOUNT1}|${CORRECT_MOUNT1}|g" "$FILE"
            # corrected mount script takes effect on next reboot; re-mounting /tmp
            # live would hide the PrivateTmp directories of running services
        fi
        
        # Check and correct the second pattern
        if grep -qF -- "$INCORRECT_MOUNT2" "$FILE"; then
            # echo "Incorrect mount command found (second pattern). Correcting it now..."
            sed -i "s|${INCORRECT_MOUNT2}|${CORRECT_MOUNT2}|g" "$FILE"
            # corrected mount script takes effect on next reboot; re-mounting /tmp
            # live would hide the PrivateTmp directories of running services
        fi
    fi
}

fix_mount_loop_order() {
  # existing installs: mount-loop.service was ordered only After=local-fs.target
  # so it raced PrivateTmp= services at boot (chronyd 226/NAMESPACE on EL8).
  # add an ordering drop-in; takes effect on next reboot. never re-run
  # mount-loop.sh live as that stacks a second mount over /tmp
  local unit=/etc/systemd/system/mount-loop.service
  local dropin_dir=/etc/systemd/system/mount-loop.service.d
  if [[ -f "$unit" && -f /usr/local/bin/mount-loop.sh ]] && grep -qF -- "ExecStart=/usr/local/bin/mount-loop.sh" "$unit"; then
    # no --value: unsupported on systemd 219 (EL7)
    if ! systemctl show -p Before mount-loop.service 2>/dev/null | grep -qwF sysinit.target || ! systemctl show -p DefaultDependencies mount-loop.service 2>/dev/null | grep -q "=no$"; then
      mkdir -p "$dropin_dir"
      cat > "$dropin_dir/centminmod-order.conf" <<EOF
[Unit]
DefaultDependencies=no
After=local-fs.target
Before=systemd-tmpfiles-setup.service sysinit.target shutdown.target
Conflicts=shutdown.target
EOF
      systemctl daemon-reload >/dev/null 2>&1
      if [[ "$(systemctl is-failed chronyd 2>/dev/null)" = "failed" && "$(systemctl is-active mount-loop.service 2>/dev/null)" = "active" ]] && mountpoint -q /tmp; then
        systemctl restart chronyd >/dev/null 2>&1
      fi
    fi
  fi
}

fix_vartmp_stray_symlink() {
  # earlier installs left a stray /var/tmp/tmp -> /tmp symlink behind
  # (ln -s /tmp /var/tmp against an existing /var/tmp directory)
  if [[ ! -L /var/tmp && -L /var/tmp/tmp && "$(readlink /var/tmp/tmp)" = "/tmp" ]]; then
    rm -f /var/tmp/tmp
  fi
}

rsync_backport_install() {
  # Almalinux provides a Rsync backport YUM repo that supports latest
  # rsync 3.2.3+ versions which support zstd and xxhash 
  # like outlined at https://community.centminmod.com/threads/custom-rsync-3-2-3-rpm-builds-with-xxhash-zstd-support-for-centos-7.20768/
  # el8 native rsync is 3.1.3 and el9 native rsync is 3.2.3
  # Almalinux backport report has rsync 3.2.7+
  if [[ "$ALMALINUX_EIGHT" -eq '8' || "$ALMALINUX_NINE" -eq '9' || "$RSYNC_BACKPORT_REPO" = [yY] ]] && [ ! -f /etc/yum.repos.d/almalinux-backports-rsync.repo ]; then
    curl -L https://repo.almalinux.org/backports/almalinux-backports-rsync.repo --output /etc/yum.repos.d/almalinux-backports-rsync.repo
    yum -y update rsync
    echo
    echo "Backport Rsync 3.2.7+ YUM Repo Setup Installed"
    echo
    echo "EL7 default uses Rsync 3.1.2"
    echo "EL8 default uses Rsync 3.1.3"
    echo "EL9 default uses Rsync 3.2.3"
    echo
    echo "Rsync 3.2.3 adds zstd & xxhash support"
    echo "https://community.centminmod.com/threads/custom-rsync-3-2-3-rpm-builds-with-xxhash-zstd-support-for-centos-7.20768/"
    echo
    /usr/bin/rsync --version
    echo
  fi
}

elnine_perl_check() {
  if [[ "$CENTOS_NINE" -eq '9' && ! -f /usr/share/perl5/diagnostics.pm ]]; then
    # required for mysqltuner.pl
    $YUMDNFBIN -q -y install perl-diagnostics
  fi
}

fix_wordpress_accept_encoding() {
  #/usr/local/nginx/conf/wpincludes/${vhostname}/php-fastcgicache.conf
  #/usr/local/nginx/conf/php-rediscache.conf
  #/usr/local/nginx/conf/php-rediscache-shortttl.conf
  files=(
    "/usr/local/nginx/conf/php-rediscache.conf"
    "/usr/local/nginx/conf/php-rediscache-shortttl.conf"
  )
   
  # Check and modify specified files
  for file in "${files[@]}"; do
    if [ -f "$file" ]; then
      if grep -q "\$request_uri\$http_accept_encoding" "$file" 2>/dev/null; then
        sed -i 's/\$request_uri\$http_accept_encoding/\$request_uri\$normalized_encoding/g' "$file"
        # echo "Modified: $file"
      fi
    fi
  done
  
  # Check and modify files matching the wildcard pattern
  if [ -d /usr/local/nginx/conf/wpincludes ]; then
    find /usr/local/nginx/conf/wpincludes -type f -name "php-fastcgicache.conf" | while read file; do
      if [ -f "$file" ]; then
        if grep -q "\$request_uri\$http_accept_encoding" "$file"; then
          sed -i 's/\$request_uri\$http_accept_encoding/\$request_uri\$normalized_encoding/g' "$file"
          # echo "Modified: $file"
        fi
      fi
    done
  fi
}

normalize_accept_encoding() {
  # https://community.centminmod.com/posts/98553/
  # fresh installs run this before /usr/local/nginx/conf exists; the copied
  # template already ships normalize_encoding.conf and includes it
  if [[ -d /usr/local/nginx/conf && ! -f /usr/local/nginx/conf/normalize_encoding.conf ]]; then
cat > /usr/local/nginx/conf/normalize_encoding.conf <<EOF
map \$http_accept_encoding \$normalized_encoding {
    ~*br     br;
    ~*gzip   gzip;
    default  "";
}
EOF
  fi

  [ -f /usr/local/nginx/conf/nginx.conf ] || return 0
  NORMALIZE_ACCEPT_ENCODING_INCLUDECHECK=$(grep '/usr/local/nginx/conf/normalize_encoding.conf' /usr/local/nginx/conf/nginx.conf)
  if [[ -z "$NORMALIZE_ACCEPT_ENCODING_INCLUDECHECK" ]]; then
    # echo
    # echo "include file /usr/local/nginx/conf/normalize_encoding.conf add to nginx.conf"
    sed -i 's|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;\ninclude \/usr\/local\/nginx\/conf\/normalize_encoding.conf;|g' /usr/local/nginx/conf/nginx.conf
    cmservice_if_enabled nginx restart >/dev/null 2>&1
    service nginx php-fpm >/dev/null 2>&1
  fi
}

push_check_updates_cronsetup() {
  if [[ -z "$(crontab -l 2>&1 | grep '/usr/local/src/centminmod/tools/check-for-updates.sh')" && -f "/usr/local/src/centminmod/tools/check-for-updates.sh" ]]; then
    mkdir -p /etc/centminmod/cronjobs/
    crontab -l > /etc/centminmod/cronjobs/cronjoblist-before-check-forum-updates.txt
    sed -i '/check-for-updates.sh/d' /etc/centminmod/cronjobs/cronjoblist-before-check-forum-updates.txt
    echo "20 2,14 * * * /usr/local/src/centminmod/tools/check-for-updates.sh all >/dev/null 2>&1" >> /etc/centminmod/cronjobs/cronjoblist-before-check-forum-updates.txt
    crontab /etc/centminmod/cronjobs/cronjoblist-before-check-forum-updates.txt
  fi
}

fix_remi_repo_gpgcheck() {
  if [[ "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' ]] && [[ "$(grep repo_gpgcheck=1 /etc/yum.repos.d/remi.repo)" ]]; then
    echo
    echo "disabling repo_gpgcheck for REMI... please wait"
    sed -i 's|repo_gpgcheck=1|repo_gpgcheck=0|g' /etc/yum.repos.d/remi*.repo
    yum -q clean all
    yum -q makecache
    grep repo_gpgcheck /etc/yum.repos.d/remi*.repo
    echo "disabled repo_gpgcheck for REMI..."
  fi
}

switch_mariadbtenfour_archives() {
  if [ -f /etc/yum.repos.d/mariadb.repo ]; then
    if grep -q "http://yum.mariadb.org/10.4/centos6-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.4/centos6-amd64|https://archive.mariadb.org/mariadb-10.4/yum/centos6-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi

    if grep -q "http://yum.mariadb.org/10.4/centos7-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.4/centos7-amd64|https://archive.mariadb.org/mariadb-10.4/yum/centos7-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  
    if grep -q "http://yum.mariadb.org/10.4/centos8-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.4/centos8-amd64|https://archive.mariadb.org/mariadb-10.4/yum/centos8-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi

    if grep -q "https://yum.mariadb.org/10.4/centos8-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.4/centos8-amd64|https://archive.mariadb.org/mariadb-10.4/yum/centos8-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi

    if grep -q "http://mirror.rackspace.com/mariadb/yum/10.4/centos7-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://mirror.rackspace.com/mariadb/yum/10.4/centos7-amd64|https://archive.mariadb.org/mariadb-10.4/yum/centos7-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  
    if grep -q "http://mirror.rackspace.com/mariadb/yum/10.4/centos8-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://mirror.rackspace.com/mariadb/yum/10.4/centos8-amd64|https://archive.mariadb.org/mariadb-10.4/yum/centos8-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://mirror.rackspace.com/mariadb/yum/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi

    if grep -q "https://mirror.rackspace.com/mariadb/yum/10.4/centos8-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|https://mirror.rackspace.com/mariadb/yum/10.4/centos8-amd64|https://archive.mariadb.org/mariadb-10.4/yum/centos8-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://mirror.rackspace.com/mariadb/yum/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  
    if grep -q "https://archive.mariadb.org/PublicKey" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|https://archive.mariadb.org/PublicKey|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  fi
}

switch_mariadbtenthree_archives() {
  if [ -f /etc/yum.repos.d/mariadb.repo ]; then
    if grep -q "http://yum.mariadb.org/10.3/centos6-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.3/centos6-amd64|https://archive.mariadb.org/mariadb-10.3/yum/centos6-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi

    if grep -q "http://yum.mariadb.org/10.3/centos7-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.3/centos7-amd64|https://archive.mariadb.org/mariadb-10.3/yum/centos7-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
    
    if grep -q "http://yum.mariadb.org/10.3/centos8-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.3/centos8-amd64|https://archive.mariadb.org/mariadb-10.3/yum/centos8-amd64|' /etc/yum.repos.d/mariadb.repo
        sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  
    if grep -q "https://archive.mariadb.org/PublicKey" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|https://archive.mariadb.org/PublicKey|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  fi
}

switch_mariadbtentwo_archives() {
  if [ -f /etc/yum.repos.d/mariadb.repo ]; then
    if grep -q "http://yum.mariadb.org/10.2/centos6-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.2/centos6-amd64|https://archive.mariadb.org/mariadb-10.2/yum/centos6-amd64|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi

    if grep -q "http://yum.mariadb.org/10.2/centos7-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.2/centos7-amd64|https://archive.mariadb.org/mariadb-10.2/yum/centos7-amd64|' /etc/yum.repos.d/mariadb.repo
        # sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
    
    if grep -q "http://yum.mariadb.org/10.2/centos8-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.2/centos8-amd64|https://archive.mariadb.org/mariadb-10.2/yum/centos8-amd64|' /etc/yum.repos.d/mariadb.repo
        # sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  
    if grep -q "https://archive.mariadb.org/PublicKey" /etc/yum.repos.d/mariadb.repo; then
        # sed -i 's|https://archive.mariadb.org/PublicKey|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  fi
}

switch_mariadbtenone_archives() {
  if [ -f /etc/yum.repos.d/mariadb.repo ]; then
    if grep -q "http://yum.mariadb.org/10.1/centos6-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.1/centos6-amd64|https://archive.mariadb.org/mariadb-10.1/yum/centos6-amd64|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi

    if grep -q "http://yum.mariadb.org/10.1/centos7-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.1/centos7-amd64|https://archive.mariadb.org/mariadb-10.1/yum/centos7-amd64|' /etc/yum.repos.d/mariadb.repo
        # sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
    
    if grep -q "http://yum.mariadb.org/10.1/centos8-amd64" /etc/yum.repos.d/mariadb.repo; then
        sed -i 's|http://yum.mariadb.org/10.1/centos8-amd64|https://archive.mariadb.org/mariadb-10.1/yum/centos8-amd64|' /etc/yum.repos.d/mariadb.repo
        # sed -i 's|https://yum.mariadb.org/RPM-GPG-KEY-MariaDB|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  
    if grep -q "https://archive.mariadb.org/PublicKey" /etc/yum.repos.d/mariadb.repo; then
        # sed -i 's|https://archive.mariadb.org/PublicKey|https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY|' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  fi
}

switch_mariadb_repo_rhel_paths() {
  # MariaDB removed the centos7/centos8 yum directories for 10.6 and the
  # centos8/centos9 directories for 10.11. The rhel paths exist for both
  # versions on every mirror and on archive.mariadb.org so normalise to those.
  if [ -f /etc/yum.repos.d/mariadb.repo ]; then
    if grep -qE '^[[:space:]]*baseurl[[:space:]]*=.*/(10\.6|10\.11)/centos[789]-amd64' /etc/yum.repos.d/mariadb.repo; then
        cp -a /etc/yum.repos.d/mariadb.repo /etc/yum.repos.d/mariadb.repo.bak-$(date +%Y%m%d-%H%M%S)
        sed -i -E 's#/(10\.6|10\.11)/centos([789])-amd64#/\1/rhel\2-amd64#g' /etc/yum.repos.d/mariadb.repo
        yum -q clean all
    fi

    if grep -qE '^gpgkey=.*archive\.mariadb\.org' /etc/yum.repos.d/mariadb.repo; then
        sed -i -E 's#^gpgkey=.*archive\.mariadb\.org.*#gpgkey=https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY#' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  fi
}

switch_mariadb_repo_nus_mirror() {
  # The NUS Singapore MariaDB mirror (download.nus.edu.sg) no longer resolves,
  # which fails every yum/dnf command on SG/Asia servers whose mariadb.repo
  # was written with it. Point them at the current Singapore mirror, which
  # carries the same <version>/rhelN-amd64 yum paths and GPG key.
  if [ -f /etc/yum.repos.d/mariadb.repo ] && grep -qE 'https?://download\.nus\.edu\.sg/mirror/mariadb/yum' /etc/yum.repos.d/mariadb.repo; then
    cp -a /etc/yum.repos.d/mariadb.repo /etc/yum.repos.d/mariadb.repo.bak-nus-$(date +%Y%m%d-%H%M%S)
    sed -i -E 's#https?://download\.nus\.edu\.sg/mirror/mariadb/yum#https://mirror.djvg.sg/mariadb/yum#g' /etc/yum.repos.d/mariadb.repo
    yum -q clean all
  fi
}

switch_mariadbtenfive_archives() {
  # MariaDB 10.5 is EOL: yum.mariadb.org and its mirrors removed the 10.5
  # directories, which fails every yum/dnf command. Only archive.mariadb.org
  # still has them (centos7/8 and rhel7/8/9 amd64).
  if [ -f /etc/yum.repos.d/mariadb.repo ]; then
    if grep -qE '^[[:space:]]*baseurl[[:space:]]*=.*/10\.5/(centos[78]|rhel[789])-amd64' /etc/yum.repos.d/mariadb.repo; then
        cp -a /etc/yum.repos.d/mariadb.repo /etc/yum.repos.d/mariadb.repo.bak-$(date +%Y%m%d-%H%M%S)
        sed -i -E 's#^([[:space:]]*baseurl[[:space:]]*=[[:space:]]*).*/10\.5/((centos[78]|rhel[789])-amd64).*#\1https://archive.mariadb.org/mariadb-10.5/yum/\2#' /etc/yum.repos.d/mariadb.repo
        sed -i -E 's#^(gpgkey[[:space:]]*=[[:space:]]*).*/RPM-GPG-KEY-MariaDB$#\1https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY#' /etc/yum.repos.d/mariadb.repo
        rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
        yum -q clean all
    fi
  fi
}

setup_initial_csf_block_cronjob() {
  if [[ -f /usr/local/src/centminmod/tools/initial-csf-blocks.sh && ! "$(crontab -l | grep -F '33 */2 * * * /usr/local/src/centminmod/tools/initial-csf-blocks.sh >/dev/null 2>&1')" ]]; then
    mkdir -p /etc/centminmod/cronjobs/
    crontab -l > /etc/centminmod/cronjobs/before_initial_csf_blocklist_cronjoblist
    sed -i '/initial-csf-blocks.sh/d' /etc/centminmod/cronjobs/before_initial_csf_blocklist_cronjoblist
    echo "33 */2 * * * /usr/local/src/centminmod/tools/initial-csf-blocks.sh >/dev/null 2>&1" >> /etc/centminmod/cronjobs/before_initial_csf_blocklist_cronjoblist
    crontab /etc/centminmod/cronjobs/before_initial_csf_blocklist_cronjoblist
  fi
}

fix_ftp_csf_ports() {
  # fix csf v14.18 adding DoT DNS over TLS port 853 which broke
  # Centmin Mod initial install CSF port list configuration
  # and didn't add pure-ftpd passive port range to whitelist
  # this function runs on centmin.sh menu runs to check if
  # pure-ftpd passive port range is missing and auto re-add it
  # if script runs, there will be a backup of prior CSF Firewall
  # profile config at /var/lib/csf/backup/ named fix-ftp from
  # csf --profile backup fix-ftp
  if [ -f /usr/local/src/centminmod/tools/fix-csf-ftp-ports.sh ]; then
    chmod +x /usr/local/src/centminmod/tools/fix-csf-ftp-ports.sh
    /usr/local/src/centminmod/tools/fix-csf-ftp-ports.sh >/dev/null 2>&1
  fi
}

check_and_fix_cache_keys() {
    # fix to ensure $http_accept_encoding is included in cache keys
    TARGET_DIR1="/usr/local/nginx/conf/wpincludes"
    TARGET_DIR2="/usr/local/nginx/conf"
    SEARCH_FILE1="php-fastcgicache.conf"
    SEARCH_FILE2="php-rediscache.conf"
    # Paths to the configuration files
    CONF_PATH1="${TARGET_DIR1}/*/${SEARCH_FILE1}"
    CONF_PATH2="${TARGET_DIR2}/${SEARCH_FILE2}"

    # Check the content of each file to see if it contains the expected value
    if [ -d /usr/local/nginx/conf/wpincludes ]; then
      if ! grep -q "\$http_accept_encoding" $CONF_PATH1 2>/dev/null; then
          # echo "${SEARCH_FILE1} requires updates..."
          NEED_UPDATE=1
      fi
    fi
    
    if ! grep -q "\$http_accept_encoding" $CONF_PATH2 2>/dev/null; then
        # echo "${SEARCH_FILE2} requires updates..."
        NEED_UPDATE=1
    fi

    # If any of the files need to be updated, run the script
    if [[ "$NEED_UPDATE" -eq 1 ]]; then
        # echo "Running fix script..."
        chmod +x "${SCRIPT_DIR}/tools/fix-cache-keys.sh"
        "${SCRIPT_DIR}/tools/fix-cache-keys.sh" silent
    else
        # echo "Cache keys are already updated."
        echo
    fi
}

fix_pure_ftpd_el8() {
  if [[ -f /etc/pure-ftpd/pure-ftpd.conf && "$(grep '@sysconfigdir@/pureftpd.pdb' /etc/pure-ftpd/pure-ftpd.conf)" ]] && [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]]; then
    sed -i 's/# PureDB                       \@sysconfigdir\@\/pureftpd.pdb/PureDB                        \/etc\/pure-ftpd\/pureftpd.pdb/' /etc/pure-ftpd/pure-ftpd.conf
    service pure-ftpd restart >/dev/null 2>&1
  fi
}

fix_phpfpm_systemd_switch() {
if [[ "$CENTOS_SEVEN" -eq '7' && "$SWITCH_PHPFPM_SYSTEMD" = [yY] ]]; then
        if [[ -f /etc/systemd/system/php-fpm.service.d/failure-restart.conf && "$(grep -o Unit /etc/systemd/system/php-fpm.service.d/failure-restart.conf)" = 'Unit' ]]; then
cat > "/etc/systemd/system/php-fpm.service.d/failure-restart.conf" <<TDG
[Service]
StartLimitInterval=30
StartLimitBurst=5
Restart=on-failure
RestartSec=5s
TDG
          systemctl daemon-reload
        fi
fi
}

start_limit_burst_adjust() {
  if [[ "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' ]]; then
    if [ -d /etc/systemd/system/nginx.service.d ]; then
      nginx_startlimitburst=$(awk -F '=' '/StartLimitBurst=/ {print $2}' /etc/systemd/system/nginx.service.d/failure-restart.conf)
      if [[ -f /etc/systemd/system/nginx.service.d/failure-restart.conf && "${nginx_startlimitburst}" -eq '15' ]]; then
        sed -i "s|StartLimitBurst=.*|StartLimitBurst=5|" /etc/systemd/system/nginx.service.d/failure-restart.conf
        systemctl daemon-reload
      elif [[ -f /etc/systemd/system/nginx.service.d/failure-restart.conf && "${nginx_startlimitburst}" -lt '5' ]]; then
        sed -i "s|StartLimitBurst=.*|StartLimitBurst=5|" /etc/systemd/system/nginx.service.d/failure-restart.conf
        systemctl daemon-reload
      fi
    fi
    if [ -d /etc/systemd/system/php-fpm.service.d ]; then
      phpfpm_startlimitburst=$(awk -F '=' '/StartLimitBurst=/ {print $2}' /etc/systemd/system/php-fpm.service.d/failure-restart.conf)
      if [[ -f /etc/systemd/system/php-fpm.service.d/failure-restart.conf && "${phpfpm_startlimitburst}" -eq '15' ]]; then
        sed -i "s|StartLimitBurst=.*|StartLimitBurst=5|" /etc/systemd/system/php-fpm.service.d/failure-restart.conf
        systemctl daemon-reload
      elif [[ -f /etc/systemd/system/php-fpm.service.d/failure-restart.conf && "${phpfpm_startlimitburst}" -lt '5' ]]; then
        sed -i "s|StartLimitBurst=.*|StartLimitBurst=5|" /etc/systemd/system/php-fpm.service.d/failure-restart.conf
        systemctl daemon-reload
      fi
    fi
    if [ -d /etc/systemd/system/redis.service.d/ ]; then
      redis_startlimitburst=$(awk -F '=' '/StartLimitBurst=/ {print $2}' /etc/systemd/system/redis.service.d/failure-restart.conf)
      if [[ -f /etc/systemd/system/redis.service.d/failure-restart.conf && "${redis_startlimitburst}" -eq '15' ]]; then
        sed -i "s|StartLimitBurst=.*|StartLimitBurst=5|" /etc/systemd/system/redis.service.d/failure-restart.conf
        systemctl daemon-reload
      elif [[ -f /etc/systemd/system/redis.service.d/failure-restart.conf && "${redis_startlimitburst}" -lt '5' ]]; then
        sed -i "s|StartLimitBurst=.*|StartLimitBurst=5|" /etc/systemd/system/redis.service.d/failure-restart.conf
        systemctl daemon-reload
      fi
    fi
  fi
}

nginx_systemd_switch() {
if [[ "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' || "$CENTOS_SEVEN" = '7' ]] && [[ -f /etc/init.d/nginx && "$SWITCH_NGINX_SYSTEMD" = [yY] ]]; then
    rm -f /etc/init.d/nginx
    if [ ! -f /usr/bin/file ]; then
        yum -q -y install file
    fi
    if [ ! -f /usr/bin/dos2unix ]; then
        yum -q -y install dos2unix
    fi
    # CENTOS_EIGHT = 8 nginx systemd service file
    mkdir -p /etc/systemd/system/nginx.service.d/
    if [[ "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' || "$CENTOS_SEVEN" = '7' ]] && [[ ! -f /etc/systemd/system/nginx.service.d/openfileslimit.conf ]]; then
        echo "Initial Install: Update nginx for LimitNOFILE=1048576"
cat > "/etc/systemd/system/nginx.service.d/openfileslimit.conf" <<TDG
[Service]
LimitNOFILE=1048576
TDG
        systemctl daemon-reload
    fi
    if [[ "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' ]] && [[ ! -f /etc/systemd/system/nginx.service.d/failure-restart.conf ]]; then
        echo "setup /etc/systemd/system/nginx.service.d/failure-restart.conf"
cat > "/etc/systemd/system/nginx.service.d/failure-restart.conf" <<TDG
[Unit]
StartLimitIntervalSec=30
StartLimitBurst=5

[Service]
Restart=on-failure
RestartSec=5s
TDG
        systemctl daemon-reload
    elif [[ "$CENTOS_SEVEN" = '7' && ! -f /etc/systemd/system/nginx.service.d/failure-restart.conf ]] || [[ "$CENTOS_SEVEN" = '7' && "$(grep -o Unit /etc/systemd/system/nginx.service.d/failure-restart.conf)" = 'Unit' ]]; then
        echo "setup /etc/systemd/system/nginx.service.d/failure-restart.conf"
cat > "/etc/systemd/system/nginx.service.d/failure-restart.conf" <<TDG
[Service]
StartLimitInterval=30
StartLimitBurst=5
Restart=on-failure
RestartSec=5s
TDG
        systemctl daemon-reload
    fi

cat > /usr/lib/systemd/system/nginx.service <<EOF
[Unit]
Description=Centmin Mod NGINX Server
After=syslog.target network-online.target remote-fs.target nss-lookup.target
Wants=network-online.target

[Service]
Type=forking
PIDFile=/usr/local/nginx/logs/nginx.pid
ExecStartPre=/usr/local/sbin/nginx -t
ExecStart=/usr/local/sbin/nginx -c /usr/local/nginx/conf/nginx.conf
ExecReload=/bin/sh -c "/bin/kill -s HUP \$(/bin/cat /usr/local/nginx/logs/nginx.pid)"
ExecStop=/bin/sh -c "/bin/kill -s TERM \$(/bin/cat /usr/local/nginx/logs/nginx.pid)"

[Install]
WantedBy=multi-user.target
EOF

echo "service nginx stop" >/usr/bin/ngxstop ; chmod 700 /usr/bin/ngxstop
echo "service nginx start" >/usr/bin/ngxstart ; chmod 700 /usr/bin/ngxstart
echo "service nginx restart" >/usr/bin/ngxrestart ; chmod 700 /usr/bin/ngxrestart
echo "service nginx reload" >/usr/bin/ngxreload ; chmod 700 /usr/bin/ngxreload

echo "service nginx stop;service php-fpm stop" >/usr/bin/npstop ; chmod 700 /usr/bin/npstop
echo "service nginx start;service php-fpm start" >/usr/bin/npstart ; chmod 700 /usr/bin/npstart
echo "service nginx restart;systemctl restart php-fpm" >/usr/bin/nprestart ; chmod 700 /usr/bin/nprestart
echo "service nginx reload;service php-fpm reload" >/usr/bin/npreload ; chmod 700 /usr/bin/npreload

systemctl start nginx >/dev/null 2>&1
systemctl enable nginx >/dev/null 2>&1
systemctl status nginx --no-pager >/dev/null 2>&1

fi # CENTOS_EIGHT = 8 nginx systemd service file
if [[ "$CENTOS_SEVEN" = '7' && -f /etc/systemd/system/nginx.service.d/failure-restart.conf && "$(grep -o Unit /etc/systemd/system/nginx.service.d/failure-restart.conf)" = 'Unit' ]]; then
        # echo "fix setup /etc/systemd/system/nginx.service.d/failure-restart.conf"
cat > "/etc/systemd/system/nginx.service.d/failure-restart.conf" <<TDG
[Service]
StartLimitInterval=30
StartLimitBurst=5
Restart=on-failure
RestartSec=5s
TDG
        systemctl daemon-reload
fi
if [[ "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' || "$CENTOS_SEVEN" = '7' ]] && [[ ! -f /etc/init.d/nginx && "$SWITCH_NGINX_SYSTEMD" = [yY] && "$(grep 'init.d' /usr/bin/ngxreload)" ]]; then
  echo "service nginx stop" >/usr/bin/ngxstop ; chmod 700 /usr/bin/ngxstop
  echo "service nginx start" >/usr/bin/ngxstart ; chmod 700 /usr/bin/ngxstart
  echo "service nginx restart" >/usr/bin/ngxrestart ; chmod 700 /usr/bin/ngxrestart
  echo "service nginx reload" >/usr/bin/ngxreload ; chmod 700 /usr/bin/ngxreload
  
  echo "service nginx stop;service php-fpm stop" >/usr/bin/npstop ; chmod 700 /usr/bin/npstop
  echo "service nginx start;service php-fpm start" >/usr/bin/npstart ; chmod 700 /usr/bin/npstart
  echo "service nginx restart;systemctl restart php-fpm" >/usr/bin/nprestart ; chmod 700 /usr/bin/nprestart
  echo "service nginx reload;service php-fpm reload" >/usr/bin/npreload ; chmod 700 /usr/bin/npreload
  
  systemctl start nginx >/dev/null 2>&1
  systemctl enable nginx >/dev/null 2>&1
  systemctl status nginx --no-pager >/dev/null 2>&1
elif [[ "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' || "$CENTOS_SEVEN" = '7' ]] && [[ ! -f /etc/init.d/nginx && "$SWITCH_NGINX_SYSTEMD" = [yY] ]]; then
  # one-shot repair of a running nginx missing its boot symlink; respects a
  # later admin `systemctl disable nginx`
  cmservice_enable_once nginx
fi
}

ngx_modern_ciphers_setup() {
  if [[ -d /usr/local/nginx/conf/ssl && ! -f /usr/local/nginx/conf/ssl/dhparam.pem ]]; then
if [[ "$NGINX_DHPARAM_SIZE" = '3072' ]]; then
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
-----END DH PARAMETERS-----' > /usr/local/nginx/conf/ssl/dhparam.pem
elif [[ "$NGINX_DHPARAM_SIZE" = '2048' ]]; then
  echo '-----BEGIN DH PARAMETERS-----
MIIBCAKCAQEA//////////+t+FRYortKmq/cViAnPTzx2LnFg84tNpWp4TZBFGQz
+8yTnc4kmz75fS/jY2MMddj2gbICrsRhetPfHtXV/WVhJDP1H18GbtCFY2VVPe0a
87VXE15/V8k1mE8McODmi3fipona8+/och3xWKE2rec1MKzKT0g6eXq8CrGCsyT7
YdEIqUuyyOP7uWrat2DX9GgdT0Kj3jlN9K5W7edjcrsZCwenyO4KbXCeAvzhzffi
7MA0BM0oNC9hkXL+nOmFg/+OTxIy7vKBg8P+OxtMb61zO7X8vC7CIAXFjvGDfRaD
ssbzSibBsu/6iGtCOGEoXJf//////////wIBAg==
-----END DH PARAMETERS-----' > /usr/local/nginx/conf/ssl/dhparam.pem
fi
  fi
}

disable_rpmforge() {
  if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    sed -i 's|enabled .*|enabled = 0|g' /etc/yum.repos.d/rpmforge.repo
  fi
}

check_php_cainfo_file() {
  # https://curl.se/docs/caextract.html
  if [ ! -f /etc/ssl/certs/cacert.pem ]; then
      wget -q -O /etc/ssl/certs/cacert.pem $CURL_CACERTURL
  elif [[ "$(find /etc/ssl/certs/cacert.pem -mtime +90 >/dev/null 2>&1; echo $?)" = '0' && -f /etc/ssl/certs/cacert.pem ]]; then
      # redownload if older than 90 days
      wget -q -O /etc/ssl/certs/cacert.pem $CURL_CACERTURL
  fi
}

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

jetpack_ip_whitelist_cronsetup() {
  if [[ -f /usr/local/src/centminmod/tools/jetpackips.sh && ! -f /usr/local/nginx/conf/jetpack_whitelist_ip.conf ]]; then
      # block xml-rpc.php completely with whitelist exception for
      # jetpack wordpress plugin's IP addresses https://jetpack.com/support/how-to-add-jetpack-ips-allowlist/
      mkdir -p /etc/centminmod/cronjobs/
      crontab -l > /etc/centminmod/cronjobs/before_jetpack_ip_whitelist_cronjoblist
      sed -i '/jetpackips/d' /etc/centminmod/cronjobs/before_jetpack_ip_whitelist_cronjoblist
      echo "11 */12 * * * /usr/local/src/centminmod/tools/jetpackips.sh >/dev/null 2>&1" >> /etc/centminmod/cronjobs/before_jetpack_ip_whitelist_cronjoblist
      crontab /etc/centminmod/cronjobs/before_jetpack_ip_whitelist_cronjoblist
      /usr/local/src/centminmod/tools/jetpackips.sh >/dev/null 2>&1
  fi
}

# Menu 22 query maps made before 141.00beta01 match a tracking parameter name anywhere in the
# query: Cache Enabler sites served the cached page, and fastcgi_cache sites a 302 redirect that
# dropped the query, for ?s=utm or ?utm_source=x&page=2. A map holding only stock entries gets the
# current map from inc/wpsetup.inc; a customised map is left unchanged. nginx reloads only when
# a map changed
update_wp_query_maps() {
  local spec f name tag rc tmp bakdir='' changed=n
  [ -f "${SCRIPT_DIR}/inc/wpsetup.inc" ] || return 0
  command -v perl >/dev/null 2>&1 || return 0
  for spec in wpcacheenabler_map.conf:q_ignorearg:HFB wpfastcgi_cache_map.conf:wpfcgi_ignorearg:FCD; do
    IFS=: read -r f name tag <<< "$spec"
    f="/usr/local/nginx/conf/$f"
    [[ -f "$f" && ! -L "$f" ]] || continue
    tmp=$(mktemp) || return 0
    # exit 0: the updated file is on stdout, 2: map is current, 3: customised map, 1: error
    perl - "$f" "$name" "$tag" "${SCRIPT_DIR}/inc/wpsetup.inc" > "$tmp" <<'CM_WP_QUERY_MAP'
use strict;
use warnings;
my ($file, $name, $tag, $source) = @ARGV;
sub slurp { my $p = shift; open my $fh, '<', $p or exit 1; local $/; my $s = <$fh>; return $s // ''; }
sub norm { join "\n", grep { length && !/^#/ } map { (my $l = $_) =~ s/^\s+|\s+$//g; $l } split /\n/, shift; }
my ($live, $src) = (slurp($file), slurp($source));
(my $target = $file) =~ s{.*/}{};
my ($body) = $src =~ /^\s*cat\s+>[^\n]*\Q$target\E[^\n]*<<\s*\Q$tag\E\s*\n(.*?)^\Q$tag\E\s*$/ms or exit 1;
my ($new) = $body =~ /^(map \\\$args \\\$\Q$name\E \{\n.*?^\}\n)/ms or exit 1;
$new =~ s/\\([\$`\\])/$1/g;
my @blocks = $live =~ /(^[ \t]*map[ \t]+\$args[ \t]+\$\Q$name\E[ \t]*\{[ \t]*\n.*?^[ \t]*\}[ \t]*(?:\n|\z))/msg;
exit 3 unless @blocks == 1;
my $old = $blocks[0];
exit 2 if norm($old) eq norm($new);
# every tracking name the stock maps have listed since 2020, unquoted, quoted or \" escaped
my $names = qr/(?:fbclid|gclid|utm|fb_action_ids|fb_action_types|fb_source|age-verified|ao_noptimize|usqp|cn-reloaded|_ga|_ke|mc_cid|mc_eid|ref)/;
my @lines = split /\n/, norm($old);
shift @lines; pop @lines;
for (@lines) {
    next if /^default\s+0;$/;
    next if /^(?:~\*$names|~\*"$names"|\\?"~\*$names\\?")\s+1;$/;
    exit 3;
}
$live =~ s/\Q$old\E/$new/ or exit 1;
print $live;
exit 0;
CM_WP_QUERY_MAP
    rc=$?
    if [[ "$rc" -eq 0 ]]; then
      if [[ -z "$bakdir" ]]; then
        # never change a map while the running configuration fails its test
        command nginx -t >/dev/null 2>&1 || { rm -f "$tmp"; return 0; }
        bakdir="${CENTMINLOGDIR:-/root/centminlogs}/wp-query-maps-$(date +"%d%m%y-%H%M%S")"
        mkdir -p "$bakdir" || { rm -f "$tmp"; return 0; }
      fi
      if cp -a "$f" "$bakdir/" && cat "$tmp" > "$f"; then
        if command nginx -t >/dev/null 2>&1; then
          changed=y
          echo "updated the \$$name map in $f, backup in $bakdir"
        else
          cat "$bakdir/${f##*/}" > "$f"
          echo "$f: the new \$$name map failed nginx -t, original restored"
        fi
      fi
    elif [[ "$rc" -eq 3 && -d /etc/centminmod && ! -f "/etc/centminmod/.wp-query-map-custom-$name" ]]; then
      echo "$f: customised \$$name map left unchanged, see the map menu 22 writes in ${SCRIPT_DIR}/inc/wpsetup.inc"
      touch "/etc/centminmod/.wp-query-map-custom-$name"
    fi
    rm -f "$tmp"
  done
  if [[ "$changed" = y ]] && pgrep -x nginx >/dev/null 2>&1; then
    cmservice_if_enabled nginx reload >/dev/null 2>&1
  fi
}

update_cache_enabler_schemefix() {
  if [[ -d /usr/local/nginx/conf/wpincludes && $(grep 'cache-enabler/\${http_host}\${cache_uri}index' /usr/local/nginx/conf/wpincludes/*/wpcacheenabler_*.conf >/dev/null 2>&1; echo $?) -eq '0' ]]; then
    touch "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_cache_enabler_scheme_fix.log"
    {
    echo "#########################################################################"
    echo "Starting Automatic Wordpress Cache Enabler Advanced Cache Config Update"
    echo "https://community.centminmod.com/threads/20256/"
    echo
    } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_cache_enabler_scheme_fix.log"
    getce_includes=$(ls /usr/local/nginx/conf/wpincludes/*/wpcacheenabler_*.conf)
    ce_count=0
    for f in $getce_includes; do
      ce_chkold=$(grep 'cache-enabler/\${http_host}\${cache_uri}index' "$f")
      ce_chknew=$(grep 'cache-enabler/\${http_host}\${cache_uri}\${scheme}-index' "$f")
      ce_search_chkold=$(grep 'cache-enabler/\${http_host}\${cache_uri_search}index' "$f")
      ce_search_chknew=$(grep 'cache-enabler/\${http_host}\${cache_uri_search}\${scheme}-index' "$f")
      if [[ "$ce_chkold" && ! "$ce_chknew" ]] || [[ "$ce_search_chkold" ]]; then
          {
          ce_count=$((${ce_count} + 1))
          getce_domain=$(echo $f | awk -F '/' '{print $7}')
          getce_plugin_phpfile=$(find /home/nginx/domains/${getce_domain}/public -type f -name "*cache-enabler.php" | grep 'plugins/cache-enabler/cache-enabler.php')
          if [ -f "${getce_plugin_phpfile}" ]; then
              getce_ver=$(awk -F ': ' '/Version/ {print $2}' "${getce_plugin_phpfile}")
              getce_verf=$(awk -F ': ' '/Version/ {print $2}' "${getce_plugin_phpfile}" | awk -F '.' '{print $1"00"$2"00"$3}')
          fi
          echo
          echo "cache enabler plugin $getce_ver ($getce_verf)"
          echo "cache enabler v1.4.0+ cache format update for $f";
          echo "backup $f"
          echo "to ${f}-autobackup"
          \cp -af "$f" "${f}-autobackup"
          sed -i 's|cache-enabler/\${http_host}\${cache_uri}index|cache-enabler/\${http_host}\${cache_uri}\${scheme}-index|g' $f;
          sed -i 's|cache-enabler/\${http_host}\${cache_uri_search}index.html|cache-enabler/\${http_host}\${cache_uri_search}\${scheme}-index.html|g' $f;
          sed -i 's|cache-enabler/\${http_host\}${check_surl}index.html|cache-enabler/\${http_host\}${check_surl}\${scheme}-index.html|g' $f;
          grep '\${scheme}' "$f"
          } 2>&1 >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_cache_enabler_scheme_fix.log"
      fi
      echo "ce_count=$ce_count updated: $getce_domain"
      if [[ "$ce_count" -gt '1' && "$(ps aufx | grep nginx | grep -v grep | grep nginx  >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cmservice_if_enabled nginx reload >/dev/null 2>&1
      fi
    done
    {
    echo
    echo "Completed Automatic Wordpress Cache Enabler Advanced Cache Config Update"
    echo "saved log at ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_cache_enabler_scheme_fix.log"
    echo "#########################################################################"
    } 2>&1 | tee -a "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_cache_enabler_scheme_fix.log"
  fi
}

fix_nasm() {
  if [[ -f /etc/yum.repos.d/nasm.repo && -f /usr/bin/nasm && "$(yum versionlock list | grep -o nasm)" != 'nasm' ]]; then
    yum -q versionlock nasm >/dev/null 2>&1
  fi
}

imagemagick_heif() {
  if [[ -f /etc/yum.repos.d/remi.repo && "$IMAGEMAGICK_HEIF" = [yY] && "$CENTOS_EIGHT" = '8' && ! "$(rpm -qa ImageMagick-heic)" ]]; then
    echo
    echo "Install ImageMagick-heic one time only"
    echo "https://blog.remirepo.net/post/2019/05/22/HEIC-HEIF-images-support"
    libheif_install || return $?
    yum -q -y install ImageMagick-heic --enablerepo=remi
    if [[ "$(rpm -qa ImageMagick-heic | grep -o 'ImageMagick-heic')" ]]; then
      echo "ImageMagick-heic installed"
      yum -q versionlock delete ImageMagick-heic
      yum -q versionlock ImageMagick-heic
    else
      echo "ImageMagick-heic install failed"
    fi
  elif [[ -f /etc/yum.repos.d/remi.repo && "$IMAGEMAGICK_HEIF" = [yY] && "$CENTOS_SEVEN" = '7' && ! "$(rpm -qa ImageMagick6-heic)" ]]; then
    echo
    echo "Install ImageMagick6-heic one time only"
    echo "https://blog.remirepo.net/post/2019/05/22/HEIC-HEIF-images-support"
    libheif_install || return $?
    yum -q -y install ImageMagick6-heic --enablerepo=remi
    if [[ "$(rpm -qa ImageMagick6-heic | grep -o 'ImageMagick6-heic')" ]]; then
      echo "ImageMagick6-heic installed"
      yum -q versionlock delete ImageMagick6-heic
      yum -q versionlock ImageMagick6-heic
    else
      echo "ImageMagick6-heic install failed"
    fi
  elif [[ -f /etc/yum.repos.d/remi.repo && "$IMAGEMAGICK_HEIF" = [yY] && "$CENTOS_SIX" = '6' && ! "$(rpm -qa ImageMagick6-heic)" ]]; then
    echo
    echo "Install ImageMagick6-heic one time only"
    echo "https://blog.remirepo.net/post/2019/05/22/HEIC-HEIF-images-support"
    libheif_install || return $?
    yum -q -y install ImageMagick6-heic --enablerepo=remi
    if [[ "$(rpm -qa ImageMagick6-heic | grep -o 'ImageMagick6-heic')" ]]; then
      echo "ImageMagick6-heic installed"
      yum -q versionlock delete ImageMagick6-heic
      yum -q versionlock ImageMagick6-heic
    else
      echo "ImageMagick6-heic install failed"
    fi
  fi
}

phpmyadmin_composer_fix() {
  # https://github.com/centminmod/phpmyadmin/commit/fb0fe48d799fcc60b6a807c9dc9fb64412e127a2
  if [ -f /root/tools/phpmyadmin_update.sh ]; then
    sed -i 's/^php composer.phar update --no-dev/echo y | php composer.phar update --no-dev/g' /root/tools/phpmyadmin_update.sh
  fi
}

phpmyadmin_updater_fix() {
  if [ -f /root/tools/phpmyadmin_update.sh ]; then
    if [[ ! "$(grep 'git stash' /root/tools/phpmyadmin_update.sh)" ]]; then
      # https://community.centminmod.com/threads/phpmyadmin-doesnt-auto-update.20537/#post-86677
      sed -i 's|^echo "git pull"|echo "git stash"\ngit stash\necho "git pull"|' /root/tools/phpmyadmin_update.sh
    fi
  fi
}

initial_pip_updates() {
  initialpip=$1
  if [[ -z "$SKIP_INITIAL_PIP_UPDATES" || "$SKIP_INITIAL_PIP_UPDATES" = 'n' ]] && [ -f /usr/local/src/centminmod/tools/pip-updates.sh ]; then
    # skip initial_pip_updates    
    /usr/local/src/centminmod/tools/pip-updates.sh update "$initialpip"
  fi
}

update_webp_inc() {
  # without nginx.conf a restart would only stop a running nginx
  [ -f /usr/local/nginx/conf/nginx.conf ] || return 0
  if [[ -f /usr/local/nginx/conf/webp.conf && "$(grep -q 'webpok' /usr/local/nginx/conf/webp.conf; echo $?)" -ne '0' ]] && [[ -f /usr/local/src/centminmod/config/nginx/webp.conf && "$(grep -q 'webpok' /usr/local/src/centminmod/config/nginx/webp.conf; echo $?)" -eq '0' ]]; then
    \cp -af /usr/local/src/centminmod/config/nginx/webp.conf /usr/local/nginx/conf/webp.conf
    chown nginx:nginx /usr/local/nginx/conf/webp.conf
    cmservice_if_enabled nginx restart >/dev/null 2>&1
  fi
  if [[ ! "$(grep webp.conf /usr/local/nginx/conf/nginx.conf)" ]] && [[ -f /usr/local/nginx/conf/webp.conf && -f /usr/local/src/centminmod/config/nginx/webp.conf ]]; then
    sed -i 's|\/usr\/local\/nginx\/conf\/geoip.conf;|\/usr\/local\/nginx\/conf\/geoip.conf;\ninclude \/usr\/local\/nginx\/conf\/webp.conf;|g' /usr/local/nginx/conf/nginx.conf
    cmservice_if_enabled nginx restart >/dev/null 2>&1
  elif [[ ! "$(grep webp.conf /usr/local/nginx/conf/nginx.conf)" ]] && [[ ! -f /usr/local/nginx/conf/webp.conf && -f /usr/local/src/centminmod/config/nginx/webp.conf ]]; then
    \cp -af /usr/local/src/centminmod/config/nginx/webp.conf /usr/local/nginx/conf/webp.conf
    chown nginx:nginx /usr/local/nginx/conf/webp.conf
    sed -i 's|\/usr\/local\/nginx\/conf\/geoip.conf;|\/usr\/local\/nginx\/conf\/geoip.conf;\ninclude \/usr\/local\/nginx\/conf\/webp.conf;|g' /usr/local/nginx/conf/nginx.conf
    cmservice_if_enabled nginx restart >/dev/null 2>&1
  fi
}

cfauthorigin_cronsetup() {
  if [[ -z "$(crontab -l 2>&1 | grep '/usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh')" && -f "/usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh" ]]; then
    mkdir -p /etc/centminmod/cronjobs/
    crontab -l > /etc/centminmod/cronjobs/cronjoblist-before-cf-auth-origin-pull-update.txt
    sed -i '/cf-authenticated-origin-cert-update.sh/d' /etc/centminmod/cronjobs/cronjoblist-before-cf-auth-origin-pull-update.txt
    echo "0 0 * * 5 /usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh update >/dev/null 2>&1" >> /etc/centminmod/cronjobs/cronjoblist-before-cf-auth-origin-pull-update.txt
    crontab /etc/centminmod/cronjobs/cronjoblist-before-cf-auth-origin-pull-update.txt
  fi
}

# Auto-install the cmsec CVE cache pre-warm cron entry. Refreshes the
# /var/cache/centminmod/cmsec/*.cache files every 12 h (well inside the
# 24 h TTL) so SSH logins running config/motd/dmotd.sh's cmsec_checks()
# hit warm cache instead of paying the cold-cache cost (dnf metadata
# refresh + kernel KCONFIG probes + KernelCare kcarectl timeout).
# Idempotent: the outer grep guard skips the body once any cron entry
# referencing cmsec-prewarm.sh exists, so re-running centmin.sh never
# adds a duplicate. The inner `sed -i '/cmsec-prewarm.sh/d'` is
# defensive — it strips any stray duplicates from the backup file
# before appending the new entry on a true first install. Note that
# schedule changes in this function do NOT propagate to existing
# installs (the grep guard short-circuits); admins who want a new
# schedule must remove the old entry via `crontab -e` first.
cmsec_prewarm_cronsetup() {
  if [[ -z "$(crontab -l 2>&1 | grep '/usr/local/src/centminmod/tools/cmm-security/cmsec-prewarm.sh')" && -f "/usr/local/src/centminmod/tools/cmm-security/cmsec-prewarm.sh" ]]; then
    mkdir -p /etc/centminmod/cronjobs/
    crontab -l > /etc/centminmod/cronjobs/cronjoblist-before-cmsec-prewarm.txt
    sed -i '/cmsec-prewarm.sh/d' /etc/centminmod/cronjobs/cronjoblist-before-cmsec-prewarm.txt
    echo "17 */12 * * * /usr/local/src/centminmod/tools/cmm-security/cmsec-prewarm.sh >/dev/null 2>&1" >> /etc/centminmod/cronjobs/cronjoblist-before-cmsec-prewarm.txt
    crontab /etc/centminmod/cronjobs/cronjoblist-before-cmsec-prewarm.txt
  fi
}

# Add, repair or remove the tools/autoupdate.sh cron entry to match
# AUTOUPDATE_NGINX / AUTOUPDATE_PHP. Runs on every centmin.sh start.
autoupdate_cronsetup() {
  if [[ -f "${SCRIPT_DIR}/tools/autoupdate.sh" ]]; then
    bash "${SCRIPT_DIR}/tools/autoupdate.sh" ensure centmin.sh >/dev/null 2>&1
  fi
}

# Refuse to start while tools/autoupdate.sh is updating nginx or PHP-FPM: two
# builds at once share /svr-setup and menu 4's rollback snapshot. The
# autoupdate run itself sets CMM_AUTOUPDATE_RUN=y for its centmin-cli.sh.
autoupdate_lockcheck() {
  local au_lock=/var/run/centminmod-autoupdate.lock
  [[ "$CMM_AUTOUPDATE_RUN" = y || ! -f "$au_lock" || -L "$au_lock" ]] && return 0
  # autoupdate creates it as root's 0600 file; anything else is not its lock
  [[ "$(stat -c '%u %a' "$au_lock" 2>/dev/null)" = '0 600' ]] || return 0
  # shared: another probe at the same moment (a login, cmupdate) is not a run
  if ! flock -n -s "$au_lock" -c true 2>/dev/null; then
    # plain echo: cpcheck runs before centmin-cli.sh defines cecho
    echo "An unattended tools/autoupdate.sh nginx/PHP-FPM/OS update is running."
    echo "Wait for it to finish, see: bash ${SCRIPT_DIR}/tools/autoupdate.sh status"
    # $0 may be the /usr/bin/centmin wrapper or a relative centmin.sh
    local au_self
    au_self=$(basename "$0")
    [[ "$au_self" = centmin-cli.sh ]] || au_self=centmin.sh
    echo "To start anyway (it can clash with the running build): CMM_AUTOUPDATE_RUN=y bash ${SCRIPT_DIR}/${au_self}"
    exit 1
  fi
}

mytop_setup() {
  if [[ $(rpm -q mytop >/dev/null 2>&1; echo $?) != '0' ]]; then
      yum -y install mytop
      echo -e "host=localhost\ndb=mysql\ndelay=2\nidle=0" > /root/.mytop
      if [ ! -f /usr/local/bin/mytop ]; then
          wget -q -4 https://gist.github.com/centminmod/14419caaba4f33ffdb240b526f46e8b5/raw/mytop.pl -O /usr/local/bin/mytop
          chmod +x /usr/local/bin/mytop
          echo -e "host=localhost\ndb=mysql\ndelay=2\nidle=0\nfullqueries=1" > /root/.mytop
      fi
  fi
}

pureftpd_symlink_fix() {
  # workaround for too many levels of symbolic links
  # messages on openvz vpses & for docker el8/el9 environements
  if [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ -f /proc/user_beancounters && ! -f /etc/systemd/system/pure-ftpd.service.d/pidfile.conf ]]; then
    echo
    mkdir -p /etc/systemd/system/pure-ftpd.service.d
    echo '[Service]' > /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    echo 'PIDFile=/run/pure-ftpd.pid' >> /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    systemctl daemon-reload >/dev/null 2>&1
  elif [[ "$CENTOS_EIGHT" -eq '8' ]] && [[ -f /proc/user_beancounters && ! -f /etc/systemd/system/pure-ftpd.service.d/pidfile.conf ]]; then
    echo
    mkdir -p /etc/systemd/system/pure-ftpd.service.d
    echo '[Service]' > /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    echo 'PIDFile=/run/pure-ftpd.pid' >> /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    systemctl daemon-reload >/dev/null 2>&1
  elif [[ "$CENTOS_EIGHT" -eq '8' ]] && [[ -f /.dockerenv && ! -f /etc/systemd/system/pure-ftpd.service.d/pidfile.conf ]]; then
    echo
    mkdir -p /etc/systemd/system/pure-ftpd.service.d
    echo '[Service]' > /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    echo 'PIDFile=/run/pure-ftpd.pid' >> /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    systemctl daemon-reload >/dev/null 2>&1
  elif [[ "$CENTOS_NINE" -eq '9' ]] && [[ -f /proc/user_beancounters && ! -f /etc/systemd/system/pure-ftpd.service.d/pidfile.conf ]]; then
    echo
    mkdir -p /etc/systemd/system/pure-ftpd.service.d
    echo '[Service]' > /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    echo 'PIDFile=/run/pure-ftpd.pid' >> /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    systemctl daemon-reload >/dev/null 2>&1
  elif [[ "$CENTOS_NINE" -eq '9' ]] && [[ -f /.dockerenv && ! -f /etc/systemd/system/pure-ftpd.service.d/pidfile.conf ]]; then
    echo
    mkdir -p /etc/systemd/system/pure-ftpd.service.d
    echo '[Service]' > /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    echo 'PIDFile=/run/pure-ftpd.pid' >> /etc/systemd/system/pure-ftpd.service.d/pidfile.conf
    systemctl daemon-reload >/dev/null 2>&1
  fi
}

symlink_setup_mariadb() {
  # ensure MariaDB service startup symlink is setup (legacy chkconfig mysql alias
  # breakage). cmservice_enable_once repairs a running MariaDB at most once per
  # host, so a later admin `systemctl disable` is respected.
  # MYSQLSERVICE_DISABLED=y opts out entirely.
  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ "$MYSQLSERVICE_DISABLED" = [nN] ]]; then
    cmservice_enable_once mariadb
  fi
}

symlink_setup_emailnotify() {
  if [[ -f "${SCRIPT_DIR}/tools/emailnotify.sh" && ! -h /usr/local/bin/emailnotify ]]; then
    ln -s "${SCRIPT_DIR}/tools/emailnotify.sh" /usr/local/bin/emailnotify >/dev/null 2>&1
  fi
}

add_versionlocks() {
  if [[ -f /etc/yum/pluginconf.d/versionlock.list && $(grep -c "LibRaw-.*$" /etc/yum/pluginconf.d/versionlock.list) -eq 0 ]]; then
    yum -q versionlock LibRaw >/dev/null 2>&1
  fi
}

opt_sslcache() {
  opt_sslcache_silent=$1
  # dynamically tune nginx ssl_session_cache based on system detected memory installed
  TOTALMEM_SSLCACHE=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
  if [[ "$TOTALMEM_SSLCACHE" -gt '500000' && "$TOTALMEM_SSLCACHE" -le '800000' ]]; then
    # (20x4000)/(60x60) = 22.22 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=20
  elif [[ "$TOTALMEM_SSLCACHE" -gt '800000' && "$TOTALMEM_SSLCACHE" -le '1000000' ]]; then
    # (40x4000)/(60x60) = 44.44 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=40
  elif [[ "$TOTALMEM_SSLCACHE" -gt '1000000' && "$TOTALMEM_SSLCACHE" -le '1880000' ]]; then
    # (60x4000)/(60x60) = 66.67 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=60
  elif [[ "$TOTALMEM_SSLCACHE" -gt '1880000' && "$TOTALMEM_SSLCACHE" -le '2890000' ]]; then
    # (80x4000)/(60x60) = 88.88 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=80
  elif [[ "$TOTALMEM_SSLCACHE" -gt '2890000' && "$TOTALMEM_SSLCACHE" -le '3890000' ]]; then
    # (150x4000)/(60x60) = 166.67 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=150
  elif [[ "$TOTALMEM_SSLCACHE" -gt '3890000' && "$TOTALMEM_SSLCACHE" -le '7800000' ]]; then
    # (300x4000)/(60x60) = 333.33 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=300
  elif [[ "$TOTALMEM_SSLCACHE" -gt '7800000' && "$TOTALMEM_SSLCACHE" -le '15600000' ]]; then
    # (500x4000)/(60x60) = 555.55 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=500
  elif [[ "$TOTALMEM_SSLCACHE" -gt '15600000' && "$TOTALMEM_SSLCACHE" -le '23600000' ]]; then
    # (1000x4000)/(60x60) = 1,111.11 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=1000
  elif [[ "$TOTALMEM_SSLCACHE" -gt '23600000' ]]; then
    # (2000x4000)/(60x60) = 2,222.22 sessions/sec on 60 min ssl session cache timeout
    sslcachesize=2000
  fi
  if [[ "$NGINX_SSLCACHE_ALLOWOVERRIDE" = [yY] && ! -f /proc/user_beancounters && -f /usr/local/nginx/conf/ssl_include.conf ]]; then
    # create new nginx shared ssl cache name SSLv2 so not to conflict with any existing
    # shared ssl cache from existing ssl cache name = SSL
    sed -i "s|shared:SSL:.*|shared:SSLv2:${sslcachesize}m;|" /usr/local/nginx/conf/ssl_include.conf
    # without nginx.conf a restart would only stop a running nginx
    if [[ "$opt_sslcache_silent" != 'silent' && -f /usr/local/nginx/conf/nginx.conf ]]; then
      cmservice_if_enabled nginx restart >/dev/null 2>&1
    fi
  fi
}

less_console_verbose() {
  if [ ! -f /proc/user_beancounters ]; then
    if [[ -f /etc/sysctl.d/101-sysctl.conf && ! "$(grep 'kernel.printk' /etc/sysctl.d/101-sysctl.conf)" ]]; then
      echo 'kernel.printk=4 1 1 7' >> /etc/sysctl.d/101-sysctl.conf
      sysctl --system >/dev/null 2>&1
    elif [[ -f /etc/sysctl.conf && ! -f /etc/sysctl.d/101-sysctl.conf && ! "$(grep 'kernel.printk' /etc/sysctl.conf)" ]]; then
      echo 'kernel.printk=4 1 1 7' >> /etc/sysctl.conf
      sysctl -p >/dev/null 2>&1
    fi
  fi
}

mysql_charset_default() {
  # if you set SET_DEFAULT_MYSQLCHARSET='utf8mb4' in persistent config file
  # /etc/centminmod/custom_config.inc prior to initial Centmin Mod install
  # this routine allows changing MariaDB MySQL /etc/my.cnf default characterset
  # & collation from utf8 defaults to utf8mb4 defaults 
  # https://community.centminmod.com/posts/76010/
  if [[ -f /etc/my.cnf && "$SET_DEFAULT_MYSQLCHARSET" = 'utf8mb4' ]]; then
    sed -i 's|default-character-set=.*|default-character-set=utf8mb4|g' /etc/my.cnf
    sed -i 's|character-set-server=.*|character-set-server=utf8mb4|g' /etc/my.cnf
  elif [[ -f /etc/my.cnf && "$SET_DEFAULT_MYSQLCHARSET" = 'utf8' ]]; then
    sed -i 's|default-character-set=.*|default-character-set=utf8|g' /etc/my.cnf
    sed -i 's|character-set-server=.*|character-set-server=utf8|g' /etc/my.cnf
  fi
}

disable_avahi() {
  if [[ "$(pgrep avahi)" && -f /usr/lib/systemd/system/avahi-daemon.service ]]; then
        systemctl disable avahi-daemon.socket avahi-daemon.service >/dev/null 2>&1
        systemctl mask avahi-daemon.socket avahi-daemon.service >/dev/null 2>&1
        systemctl stop avahi-daemon.socket avahi-daemon.service >/dev/null 2>&1
        # systemctl status avahi-daemon.socket avahi-daemon.service >/dev/null 2>&1
  elif [[ "$(pgrep avahi)" && -f /etc/rc.d/init.d/avahi-daemon ]]; then
        service avahi-daemon stop >/dev/null 2>&1
        chkconfig avahi-daemon off >/dev/null 2>&1
        # service avahi-daemon status >/dev/null 2>&1
  fi
}

dft_phpupstream() {
  # without nginx.conf a restart would only stop a running nginx
  [ -f /usr/local/nginx/conf/nginx.conf ] || return 0
  if [ ! -f /usr/local/nginx/conf/default_phpupstream.conf ]; then
cat > "/usr/local/nginx/conf/default_phpupstream.conf"<<EOF
upstream dft_php {
  zone dftphp_zone 128k;
  server 127.0.0.1:9000;
  keepalive 2;
}
EOF
  fi

  DFT_SETUPPHPUPSTREAM_INCLUDECHECK=$(grep '/usr/local/nginx/conf/default_phpupstream.conf' /usr/local/nginx/conf/nginx.conf)
  if [[ -z "$DFT_SETUPPHPUPSTREAM_INCLUDECHECK" ]]; then
    # echo
    # echo "include file /usr/local/nginx/conf/default_phpupstream.conf add to nginx.conf"
    sed -i 's|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;\ninclude \/usr\/local\/nginx\/conf\/default_phpupstream.conf;|g' /usr/local/nginx/conf/nginx.conf
    cmservice_if_enabled nginx restart >/dev/null 2>&1
    service nginx php-fpm >/dev/null 2>&1
  fi
}

redetect_tlsonethree() {
  # persistent config file /etc/centminmod/custom_config.inc
  # variable OPENSSL_TLSONETHREE controls whether OpenSSL 1.1.1
  # installed Nginx enables and supports TLSv1.3 or not
  # OPENSSL_TLSONETHREE='y' enabled
  # OPENSSL_TLSONETHREE='n' disabled
  # https://community.centminmod.com/posts/63238/
  if [[ "$DISABLE_TLSONEZERO_PROTOCOL" = [yY] ]]; then
    TLSONEONEPROTOCOL_OPT=""
  else
    TLSONEONEPROTOCOL_OPT='TLSv1 '
  fi
  if [ -f /usr/local/nginx/conf/ssl-include.conf ]; then
    if [[ "$OPENSSL_TLSONETHREE" = [yY] ]]; then
      # Nginx supports TLS 1.3 ssl_protocols directive
      if [[ "$SSL_PROTOCOL_MODERN" = [yY] ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w "ssl_protocols  TLSv1 TLSv1.1 TLSv1.2 TLSv1.3;" /usr/local/nginx/conf/ssl-include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w "ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2;" /usr/local/nginx/conf/ssl-include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w 'ssl_protocols  TLSv1.1 TLSv1.2;' /usr/local/nginx/conf/ssl-include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w 'ssl_protocols  TLSv1.2;' /usr/local/nginx/conf/ssl-include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      fi
    else
      if [[ "$SSL_PROTOCOL_MODERN" = [yY] ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w "ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;" /usr/local/nginx/conf/ssl-include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w 'ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;' /usr/local/nginx/conf/ssl-include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w 'ssl_protocols  TLSv1.2 TLSv1.3;' /usr/local/nginx/conf/ssl-include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2;|" /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      fi
    fi
  elif [ -f /usr/local/nginx/conf/ssl_include.conf ]; then
    if [[ "$OPENSSL_TLSONETHREE" = [yY] ]]; then
      # Nginx supports TLS 1.3 ssl_protocols directive
      if [[ "$SSL_PROTOCOL_MODERN" = [yY] ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w "ssl_protocols  TLSv1 TLSv1.1 TLSv1.2 TLSv1.3;" /usr/local/nginx/conf/ssl_include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w "ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2;" /usr/local/nginx/conf/ssl_include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w 'ssl_protocols  TLSv1.1 TLSv1.2;' /usr/local/nginx/conf/ssl_include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w 'ssl_protocols  TLSv1.2;' /usr/local/nginx/conf/ssl_include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      fi
    else
      if [[ "$SSL_PROTOCOL_MODERN" = [yY] ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w "ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2 TLSv1.3;" /usr/local/nginx/conf/ssl_include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  ${TLSONEONEPROTOCOL_OPT}TLSv1.1 TLSv1.2;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w 'ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;' /usr/local/nginx/conf/ssl_include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$(grep -w 'ssl_protocols  TLSv1.2 TLSv1.3;' /usr/local/nginx/conf/ssl_include.conf)" ]]; then
        sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2;|" /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i "s|ssl_protocols .*|ssl_protocols  TLSv1.2;|" /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      fi
    fi
  fi
}

pzcat_install() {
  if [[ "$(nproc)" -ge '2' && ! -f /usr/bin/pzcat && -f /usr/bin/zcat && -f /usr/bin/pigz ]]; then 
    \cp -af /usr/bin/zcat /usr/bin/pzcat
    sed -i 's|exec gzip -cd|exec pigz -cd|' /usr/bin/pzcat
  fi
}

csf_udpfix() {
  # fix CSF bug to properly allow HTTP/3 QUIC UDP port 443 outbound connections
  if [[ -f /etc/csf/csf.conf && "$(grep ',44320,21,' /etc/csf/csf.conf)" ]]; then
    csf --profile backup udpout_quic_fix >/dev/null 2>&1
    sed -i 's|,44320,21,|,443,20,21,|' /etc/csf/csf.conf
    csf -ra >/dev/null 2>&1
  fi
}

csf_portflood() {
  # override default CSF Firewall PORTFLOOD values
  # PORTFLOOD_COUNT=20
  # PORTFLOOD_INTERVAL=300
  if [[ "$CSFPORTFLOOD_OVERRIDE" = [yY] && -f /etc/csf/csf.conf ]]; then
    # ensure only overriding PORTFLOOD Centmin Mod setup defaults
    # if end user made custom changes to PORTFLOOD, DO NOT override those
    if [[ "$(grep 'PORTFLOOD = "21;tcp;20;300"' /etc/csf/csf.conf)" ]]; then
      csf --profile backup portflood_adjustment >/dev/null 2>&1
      sed -i "s|PORTFLOOD = .*|PORTFLOOD = \"21;tcp;${PORTFLOOD_COUNT};${PORTFLOOD_INTERVAL}\"|" /etc/csf/csf.conf
      csf -ra >/dev/null 2>&1
    fi
  fi
}

csf_loadalert() {
    # custom high cpu load trigger email stats
    if [[ ! -f /etc/csf/load.sh && -f "${SCRIPT_DIR}/config/csf/load.sh" ]]; then
        \cp -fa "${SCRIPT_DIR}/config/csf/load.sh" /etc/csf/load.sh
        csf --profile backup cmm-before-ptload-action >/dev/null 2>&1
        sed -i "s|^PT_LOAD_ACTION = \"\"|PT_LOAD_ACTION = \"\/etc\/csf\/load.sh\"|" /etc/csf/csf.conf
        sed -i "s/^PT_LOAD_LEVEL .*/PT_LOAD_LEVEL = \"$(nproc)\"/g" /etc/csf/csf.conf
    fi
    if [[ -f /etc/csf/load.sh && -f "${SCRIPT_DIR}/config/csf/load.sh" ]]; then
      if [ ! "$(grep 'EMAILNOTIFY_SES' /etc/csf/load.sh)" ]; then
        # updated load.sh with AWS SES supported tools/emailnotify.sh routine
        \cp -fa "${SCRIPT_DIR}/config/csf/load.sh" /etc/csf/load.sh
      fi
    fi
}

disable_varnishrepo() {
  if [[ "$(rpm -ql varnish | grep -o 'not installed' >/dev/null 2>&1; echo $?)" -eq '0' && -f "$VARNISH_REPOFILE" ]]; then
    # disable varnish cache packagecloud.io yum repo
    # https://community.centminmod.com/threads/add-varnishrepo_disable-variable.14556/
    yum-config-manager --disable varnishcache_varnish41 varnishcache_varnish41-source >/dev/null 2>&1
  fi
}

csf_smtpports() {
  if [[ "$(grep -E '^TCP_OUT|^TCP6_OUT' /etc/csf/csf.conf | grep -wq '2525'; echo $?)" -ne '0' ]]; then
    sed -i "s/TCP_OUT = \"/TCP_OUT = \"2525,/g" /etc/csf/csf.conf
    sed -i "s/TCP6_OUT = \"/TCP6_OUT = \"2525,/g" /etc/csf/csf.conf
    csf -ra >/dev/null 2>&1
  fi
}

check_memcachedflush() {
  if [[ -f /usr/bin/memflush && ! -f /usr/bin/memcachedflush ]]; then
    echo "memflush --quiet --servers=localhost:11211" >/usr/bin/memcachedflush ; chmod 700 /usr/bin/memcachedflush
  fi
}

ngxmaster_openfiles() {
  # raise nginx process' open files limit from 1024
  # without nginx.conf a restart would only stop a running nginx
  [ -f /usr/local/nginx/conf/nginx.conf ] || return 0
  if [[ "$CENTOS_SEVEN" -eq '7' && -f /etc/init.d/nginx && ! "$(grep -w 'ulimit -n 524288' /etc/init.d/nginx)" ]]; then
    sed -i 's/#!\/bin\/sh/#!\/bin\/sh\nulimit -n 524288\n/' /etc/init.d/nginx
    if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' ]]; then
      systemctl daemon-reload -q
    fi
    cmservice_if_enabled nginx restart >/dev/null 2>&1
  fi
}

ngx_gzipbuffersfix() {
  # raising default gzip_buffers setting to accommodate very very
  # large javascript js file libraries that can be as large as 5+ MB
  if [[ -f /usr/local/nginx/conf/nginx.conf && "$(grep -w 'gzip_buffers      32 8k;' /usr/local/nginx/conf/nginx.conf)" ]]; then
    sed -i 's|gzip_buffers .*|gzip_buffers      1024 8k;|' /usr/local/nginx/conf/nginx.conf
    cmservice_if_enabled nginx restart >/dev/null 2>&1
  fi
}

ngx_brotlibuffersfix() {
  # raising default brotli_buffers setting to accommodate very very
  # large javascript js file libraries that can be as large as 5+ MB
  # without nginx.conf a restart would only stop a running nginx
  [ -f /usr/local/nginx/conf/nginx.conf ] || return 0
  if [[ -f /usr/local/nginx/conf/brotli_inc.conf && "$(grep -w 'brotli_buffers 32 8k;' /usr/local/nginx/conf/brotli_inc.conf)" ]]; then
    sed -i 's|brotli_buffers .*|brotli_buffers 1024 8k;|' /usr/local/nginx/conf/brotli_inc.conf
    cmservice_if_enabled nginx restart >/dev/null 2>&1
  fi
}

python_centossix_sclfix() {
  if [[ "$CENTOX_SIX" -eq '6' ]]; then
    if [[ -f /etc/yum.repos.d/CentOS-SCLo-scl.repo && ! "$(grep 'exclude =' /etc/yum.repos.d/CentOS-SCLo-scl.repo)" ]]; then
      yum-config-manager -q --save --setopt=centos-sclo-sclo.exclude=python27* >/dev/null 2>&1
    fi
    if [[ -f /etc/yum.repos.d/CentOS-SCLo-scl-rh.repo && ! "$(grep 'exclude =' /etc/yum.repos.d/CentOS-SCLo-scl-rh.repo)" ]]; then
      yum-config-manager -q --save --setopt=centos-sclo-rh.exclude=python27* >/dev/null 2>&1
    fi
  fi
}

pip_updates() {
  mkdir -p /home/piptmp
  chmod 1777 /home/piptmp
  export TMPDIR=/home/piptmp
  if [[ "$(date "+%u")" -eq '3' || "$(date "+%u")" -eq '4' || "$(date "+%u")" -eq '6' ]]; then
    # for glances and psutil as glances is installed via outdated EPEL
    # yum repo but there's a new version available
    if [[ ! -f /usr/bin/python-config ]]; then
      $YUMDNFBIN -q -y install python-devel
    fi
    if [[ -d /usr/local/lib/python3.6/site-packages/pip && "$(pip --version | grep -o 'python3.6')" && ! "$(rpm -qa python3-devel | grep -o 'python3-devel')" ]]; then
      yum -q -y install python3-devel
    fi
    if [[ "$CENTOS_SEVEN" -eq '7' && ! -d /usr/lib/python2.7/site-packages/urllib3/packages/ssl_match_hostname ]]; then
        # $YUMDNFBIN -q -y install python-urllib3 >/dev/null 2>&1
        # yum -q -y versionlock python-urllib3 >/dev/null 2>&1
        if [[ ! "$(grep 'python-urllib3' /etc/yum.conf)" ]]; then
          NEW_PYTHONURLLIB_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python-urllib3")
          sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONURLLIB_EXCLUDES|" /etc/yum.conf
        fi
        export CC='gcc'
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade urllib3
    elif [[ "$CENTOS_SEVEN" -eq '7' && -d /usr/lib/python2.7/site-packages/urllib3/packages/ssl_match_hostname ]]; then
        CHECK_PIPALL_UPDATES=$(PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip list -o --format columns)
        CHECK_PIPALL_INSTALLED=$(PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip list --format columns)
        CHECK_PIPURLLIBUPDATE=$(echo "$CHECK_PIPALL_UPDATES" | grep -o urllib3)
        if [[ "$(rpm -qa python-urllib3 | grep -o python-urllib3)" = 'python-urllib3' ]]; then
          #yum -q -y remove python-urllib3 >/dev/null 2>&1
          #yum versionlock delete python-urllib3 >/dev/null 2>&1
          yum versionlock python-urllib3 cloud-init python-requests >/dev/null 2>&1
          PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq urllib3
        fi
        if [[ ! "$(grep 'python-urllib3' /etc/yum.conf)" ]]; then
          NEW_PYTHONURLLIB_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python-urllib3")
          sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONURLLIB_EXCLUDES|" /etc/yum.conf
        fi
        if [[ ! "$(grep 'cloud-init' /etc/yum.conf)" ]]; then
          CLOUDINIT_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) cloud-init")
          sed -i --follow-symlinks "s|^exclude=.*|$CLOUDINIT_EXCLUDES|" /etc/yum.conf
        fi
        if [[ ! "$(grep 'python-requests' /etc/yum.conf)" ]]; then
          PYTHONREQUESTS_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python-requests")
          sed -i --follow-symlinks "s|^exclude=.*|$PYTHONREQUESTS_EXCLUDES|" /etc/yum.conf
        fi
        export CC='gcc'
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade urllib3
    fi
    if [[ "$CENTOS_SEVEN" -eq '7' && ! -f /usr/bin/pip ]] || [[ "$CENTOS_SIX" -eq '6' &&  ! -f /usr/bin/pip2.7 ]]; then
      if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
        $YUMDNFBIN -q -y install python2-pip >/dev/null 2>&1
        yum -q -y versionlock python2-pip >/dev/null 2>&1
        if [[ ! "$(grep 'python2-pip' /etc/yum.conf)" ]]; then
          NEW_PYTHONPIP_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python2-pip")
          sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONPIP_EXCLUDES|" /etc/yum.conf
        fi
        export CC='gcc'
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade pip
      else
        $YUMDNFBIN -q -y install python-pip >/dev/null 2>&1
        yum -q -y versionlock python-pip >/dev/null 2>&1
        if [[ ! "$(grep 'python-pip' /etc/yum.conf)" ]]; then
          NEW_PYTHONPIP_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python-pip")
          sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONPIP_EXCLUDES|" /etc/yum.conf
        fi
        export CC='gcc'
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade pip
        if [[ "$CENTOS_SIX" -eq '6' && -f "${SCRIPT_DIR}/addons/python27_install.sh" && ! -f /usr/bin/pip2.7 ]]; then
          "${SCRIPT_DIR}/addons/python27_install.sh" install
          PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade pip
          PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade setuptools
          PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade psutil
          PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade 'glances[cpuinfo,ip,raid]'
          echo
          echo "CentOS 6 python 2.7 compatibility updates completed"
          echo
        fi
      fi
    elif [[ "$CENTOS_SIX" -eq '6' && -f /usr/bin/pip2.7 ]]; then
      CHECK_PIPVER=$(PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip show pip 2>&1 | awk '/^Version: / {print $2}' | sed -e 's|\.|0|g')
      if [[ "$CHECK_PIPVER" -lt '1801' ]]; then
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade pip
      fi
    elif [[ "$CENTOS_SEVEN" -eq '7' && -f /usr/bin/pip ]]; then
      CHECK_PIPVER=$(PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip show pip 2>&1 | awk '/^Version: / {print $2}' | sed -e 's|\.||g')
      if [[ "$CHECK_PIPVER" -lt '901' ]]; then
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade pip
      fi
    fi
    if [[ "$CENTOS_SEVEN" -eq '7' && -f /usr/bin/pip && -f /usr/bin/python-config ]]; then
      CHECK_PIPALL_UPDATES=$(PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip list -o --format columns)
      CHECK_PIPALL_INSTALLED=$(PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip list --format columns)
      CHECK_PIPUPDATE=$(echo "$CHECK_PIPALL_UPDATES" | grep -o pip)
      CHECK_PSUTILUPDATE=$(echo "$CHECK_PIPALL_UPDATES" | grep -o psutil)
      CHECK_GLANCESUPDATE=$(echo "$CHECK_PIPALL_UPDATES" | grep -io glances)
      CHECK_PSUTILINSTALL=$(echo "$CHECK_PIPALL_INSTALLED" | grep -o psutil)
      CHECK_GLANCEINSTALL=$(echo "$CHECK_PIPALL_INSTALLED" | grep -io glances)
      if [[ "$(yum versionlock list | grep 'python2-pip')" ]]; then
        if [[ ! "$(grep 'python2-pip' /etc/yum.conf)" ]]; then
          NEW_PYTHONPIP_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python2-pip")
          sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONPIP_EXCLUDES|" /etc/yum.conf
        fi
      fi
      if [[ "$CHECK_PIPUPDATE" = 'pip' ]]; then
        export CC='gcc'
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade pip
        yum -q -y versionlock python2-pip >/dev/null 2>&1
        if [[ ! "$(grep 'python2-pip' /etc/yum.conf)" ]]; then
          NEW_PYTHONPIP_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python2-pip")
          sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONPIP_EXCLUDES|" /etc/yum.conf
        fi
      fi
      if [[ "$CHECK_PSUTILUPDATE" = 'psutil' || ! "$CHECK_PSUTILINSTALL" ]]; then
        export CC='gcc'
        if [[ "$(rpm -qa python2-psutil | grep -o python2-psutil)" = 'python2-psutil' ]]; then
          yum -q -y remove python2-psutil >/dev/null 2>&1
          # yum -q -y versionlock python2-psutil >/dev/null 2>&1
          if [[ ! "$(grep 'python2-psutil' /etc/yum.conf)" ]]; then
            NEW_PYTHONPSUTIL_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python2-psutil")
            sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONPSUTIL_EXCLUDES|" /etc/yum.conf
          fi
        fi
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade setuptools
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade psutil
      fi
      if [[ "$CHECK_GLANCESUPDATE" = 'Glances' || ! "$CHECK_GLANCEINSTALL" ]]; then
        export CC='gcc'
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip install -qqq --upgrade 'glances[cpuinfo,ip,raid]'
      fi
    fi
    if [[ "$CENTOS_SIX" -eq '6' && -f /usr/bin/pip2.7 && -f /usr/bin/python2.7-config ]]; then
      CHECK_PIPALL_UPDATES=$(PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 list -o --format columns)
      CHECK_PIPALL_INSTALLED=$(PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 list --format columns)
      CHECK_PIPUPDATE=$(echo "$CHECK_PIPALL_UPDATES" | grep -o pip)
      CHECK_PSUTILUPDATE=$(echo "$CHECK_PIPALL_UPDATES" | grep -o psutil)
      CHECK_GLANCESUPDATE=$(echo "$CHECK_PIPALL_UPDATES" | grep -io glances)
      CHECK_PSUTILINSTALL=$(echo "$CHECK_PIPALL_INSTALLED" | grep -o psutil)
      CHECK_GLANCEINSTALL=$(echo "$CHECK_PIPALL_INSTALLED" | grep -io glances)
      if [[ "$(yum versionlock list | grep 'python-pip')" ]]; then
        if [[ ! "$(grep 'python-pip' /etc/yum.conf)" ]]; then
          NEW_PYTHONPIP_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python-pip")
          sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONPIP_EXCLUDES|" /etc/yum.conf
        fi
      fi
      if [[ "$CHECK_PIPUPDATE" = 'pip' ]]; then
        export CC='gcc'
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade pip
        yum -q -y versionlock python-pip >/dev/null 2>&1
        if [[ ! "$(grep 'python-pip' /etc/yum.conf)" ]]; then
          NEW_PYTHONPIP_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python-pip")
          sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONPIP_EXCLUDES|" /etc/yum.conf
        fi
      fi
      if [[ "$CHECK_PSUTILUPDATE" = 'psutil' || ! "$CHECK_PSUTILINSTALL" ]]; then
        export CC='gcc'
        if [[ "$(rpm -qa python-psutil | grep -o python-psutil)" = 'python-psutil' ]]; then
          yum -q -y remove python-psutil >/dev/null 2>&1
          # yum -q -y versionlock python-psutil >/dev/null 2>&1
          if [[ ! "$(grep 'python-psutil' /etc/yum.conf)" ]]; then
            NEW_PYTHONPSUTIL_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.conf) python-psutil")
            sed -i --follow-symlinks "s|^exclude=.*|$NEW_PYTHONPSUTIL_EXCLUDES|" /etc/yum.conf
          fi
        fi
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade setuptools
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade psutil
      fi
      if [[ "$CHECK_GLANCESUPDATE" = 'Glances' || ! "$CHECK_GLANCEINSTALL" ]]; then
        export CC='gcc'
        PYTHONWARNINGS=ignore:::pip._internal.cli.base_command pip2.7 install -qqq --upgrade 'glances[cpuinfo,ip,raid]'
      fi
    fi
  fi
  unset TMPDIR
  rm -rf /home/piptmp
}

fix_phperrorlogperm() {
  if [[ -f /var/log/php-fpm/www-php.error.log && "$(stat -c %a /var/log/php-fpm/www-php.error.log | grep -qo '666'; echo $?)" -ne '0' ]]; then
    chmod 666 /var/log/php-fpm/www-php.error.log
  fi
}

march_hostcheck() {
  # smarter detection of cloud vps providers who run a mix of different
  # cpu models to prevent issues when you switch host nodes with differing 
  # cpu models causing seg faults for nginx and php-fpm
  # VPS_ASNCHECK=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} https://ipinfo.io/org)
  VPS_TOTALMEM=$(($(awk '/MemTotal/ {print $2}' /proc/meminfo)/1024))
  VPS_VIRTWHAT_GET=$(virt-what | xargs | sed -e 's|redhat ||g')
  VPS_VIRTWHAT="${VPS_VIRTWHAT_GET:-d}"
  if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
    _march_geoip=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT VPSCHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v3 2>/dev/null)
    VPS_GEOIPCHECK=$(echo "$_march_geoip" | jq -r 2>/dev/null)
    unset _march_geoip
    VPS_ASNCHECK=$(echo "$VPS_GEOIPCHECK" | jq -r '"\(.data.asn) \(.data.description_short)"' 2>/dev/null)
  elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
    _march_geoip=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT VPSCHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 2>/dev/null)
    VPS_GEOIPCHECK=$(echo "$_march_geoip" | jq -r 2>/dev/null)
    unset _march_geoip
    VPS_ASNCHECK=$(echo "$VPS_GEOIPCHECK" | jq -r '"\(.asn) \(.asOrganization)"' 2>/dev/null)
  fi
  if [[ ! -z "${VPS_VIRTWHAT_GET}" && "$(echo "${VPS_ASNCHECK}" | grep -E -i -o 'upcloud|linode|digitalocean|digital ocean|vultr|choopa|hetzner|frantech|hostus|ramnode|amazon|google|microsoft|mammoth|contabo|netcup|ibm|softlayer|oracle|alibaba|ovh|leaseweb|scaleway|bluehost|siteground|a2hosting|rackspace|liquidweb|akamai|bigscoots|hivelocity|dedipath|ponynet|multa|telkomnet|heymman|webnx|quadranet|clouvider|ipxo|singlehop|strasmore|racknerd|inmotion|aruba|colocrossing|inception|terrahost|hosthatch|huawei|secured|quickpacket|interserver|aliyun|alicloud|fpt|steadfast|godaddy|go daddy|hostmania|host1|internap|mivocloud|psychz|reliablesite|hostwinds|nodisto|ransom|viet|worldstream|xtom')" && "$MARCH_TARGETNATIVE_ALWAYS" != [yY] ]]; then
    MARCH_TARGETNATIVE='n'
    NGX_GSPLITDWARF='n'
    PHP_GSPLITDWARF='n'
    if [[ -f /etc/centminmod/custom_config.inc && ! "$(grep 'MARCH_TARGETNATIVE' /etc/centminmod/custom_config.inc)" ]]; then
      echo -e "\nMARCH_TARGETNATIVE='n'" >> /etc/centminmod/custom_config.inc
    elif [[ ! -f /etc/centminmod/custom_config.inc && "$INITIALINSTALL" = [yY] ]]; then
      touch /etc/centminmod/custom_config.inc
      echo -e "\nMARCH_TARGETNATIVE='n'" >> /etc/centminmod/custom_config.inc
    elif [[ ! -f /etc/centminmod/custom_config.inc && "$INITIALINSTALL" != [yY] ]]; then
      touch /etc/centminmod/custom_config.inc
      echo -e "\nMARCH_TARGETNATIVE='n'" >> /etc/centminmod/custom_config.inc
    fi
  fi
}

nginxlargefile_fix() {
  if [[ -f /usr/local/nginx/conf/nginx.conf ]]; then
    nginxfix_count=0
    if [[ "$(grep -w 'client_max_body_size 10m' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|client_max_body_size 10m|client_max_body_size 200m|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=1
    fi
    if [[ "$(grep -w 'client_max_body_size 50m' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|client_max_body_size 50m|client_max_body_size 200m|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=1
    fi
    if [[ "$(grep -w 'client_max_body_size 200m' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|client_max_body_size 200m|client_max_body_size 1024m|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=1
    fi
    if [[ "$(grep -w 'output_buffers   8 256k;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|output_buffers   8 256k;|output_buffers   1 512k;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    if [[ "$(grep -w 'output_buffers   1 512K;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|output_buffers   1 512K;|output_buffers   2 32k;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    if [[ "$(grep -w 'send_timeout     10s;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|send_timeout     10s;|send_timeout     60s;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    if [[ "$(grep -w 'send_timeout     15s;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|send_timeout     15s;|send_timeout     60s;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    if [[ "$(grep -w 'send_timeout     30s;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|send_timeout     30s;|send_timeout     60s;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    if [[ "$(grep -w 'client_body_timeout 60s;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|client_body_timeout 60s;|client_body_timeout 10s;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    if [[ "$(grep -w 'client_body_timeout 10s;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|client_body_timeout 10s;|client_body_timeout 30s;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    if [[ "$(grep -w 'client_header_timeout  5s;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|client_header_timeout  5s;|client_header_timeout  10s;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    if [[ "$(grep -w 'client_header_timeout  10s;' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|client_header_timeout  10s;|client_header_timeout  30s;|' /usr/local/nginx/conf/nginx.conf
      nginxfix_count=$(($nginxfix_count+1))
    fi
    HOME_DISKTYPE=$(df -T /home | tail -1 | awk '{print $2}')
    # check if directio_alignment directive exists in nginx.conf and auto add if needed
    if [[ ! "$(grep -w 'directio_alignment' /usr/local/nginx/conf/nginx.conf)" ]]; then
      if [[ "$HOME_DISKTYPE" = 'ext4' ]]; then
        sed -i 's|^ directio  4m;| directio  4m;\n directio_alignment 512;|' /usr/local/nginx/conf/nginx.conf
      elif [[ "$HOME_DISKTYPE" = 'xfs' ]]; then
        sed -i 's|^ directio  4m;| directio  4m;\n directio_alignment 4096;|' /usr/local/nginx/conf/nginx.conf
      else
        sed -i 's|^ directio  4m;| directio  4m;\n directio_alignment 512;|' /usr/local/nginx/conf/nginx.conf
      fi
      nginxfix_count=$(($nginxfix_count+1))
    fi
    # check if filesystem is ext4 or xfs and set directio_alignment appropriately
    if [[ "$HOME_DISKTYPE" = 'ext4' ]]; then
      if [[ "$(grep -w 'directio_alignment 4096;' /usr/local/nginx/conf/nginx.conf)" ]]; then
        sed -i 's|directio_alignment 4096;|directio_alignment 512;|' /usr/local/nginx/conf/nginx.conf
        nginxfix_count=$(($nginxfix_count+1))
      fi
    elif [[ "$HOME_DISKTYPE" = 'xfs' ]]; then
      if [[ "$(grep -w 'directio_alignment 512;' /usr/local/nginx/conf/nginx.conf)" ]]; then
        sed -i 's|directio_alignment 512;|directio_alignment 4096;|' /usr/local/nginx/conf/nginx.conf
        nginxfix_count=$(($nginxfix_count+1))
      fi
    fi
    if [[ "$AUTOTUNE_CLIENTMAXBODY" = [yY] ]]; then
      # auto calculate client_max_body_size size and auto tune in nginx.conf to largest file
      # detected in /home/nginx/domains/*/public vhost public web roots and is greater than
      # the size of the existing nginx.conf set client_max_body_size directive only
      GET_CLIENTMAXBODY=$(awk '/client_max_body_size/ {print $2}' /usr/local/nginx/conf/nginx.conf | grep -v '#')
      if [[ "$(echo $GET_CLIENTMAXBODY | grep 'm')" ]]; then
        GET_CLIENTMAXBODYSIZE=$(($(awk '/client_max_body_size/ {print $2}' /usr/local/nginx/conf/nginx.conf | grep -v '#' | sed -e 's|m;||'| head -n1)))
        CLIENTMAXBODYSIZEMB="$GET_CLIENTMAXBODYSIZE"
        CLIENTMAXBODYSIZEKB=$(($GET_CLIENTMAXBODYSIZE * 1024))
      elif [[ "$(echo $GET_CLIENTMAXBODY | grep 'k')" ]]; then
        GET_CLIENTMAXBODYSIZE=$(($(awk '/client_max_body_size/ {print $2}' /usr/local/nginx/conf/nginx.conf | grep -v '#' | sed -e 's|k;||'| head -n1)))
        CLIENTMAXBODYSIZEMB=$(($GET_CLIENTMAXBODYSIZE / 1024))
        CLIENTMAXBODYSIZEKB="$GET_CLIENTMAXBODYSIZE"
      fi
      if [[ -z "$(find /home/nginx/domains/ -maxdepth 1 -type d \( ! -wholename /home/nginx/domains/ \))" || -z "$CLIENTMAXBODYSIZEMB" ]]; then
        CHECKMAXFILESIZE_VHOSTS=0
      else
        CHECKMAXFILESIZE_VHOSTS=$(find /home/nginx/domains/*/public -maxdepth 4 -size +"${CLIENTMAXBODYSIZEMB}"M -type f -printf '%s %p\n'|sort -nr|awk 'NR == 1 {print $1}')
      fi
      if [[ "$CHECKMAXFILESIZE_VHOSTS" -ge '1' ]]; then
        MAXFILESIZE_VHOSTS=$(echo $(($CHECKMAXFILESIZE_VHOSTS * 1024 / 1000 / 1024)))
        CLIENTMAXBODYSIZEKB_THRESHOLD='5242880'
        if [[ "$MAXFILESIZE_VHOSTS" -ge "$CLIENTMAXBODYSIZEKB" && "$MAXFILESIZE_VHOSTS" -le "$CLIENTMAXBODYSIZEKB_THRESHOLD" ]]; then
            SET_MAXBODYSIZE=$(($MAXFILESIZE_VHOSTS/1024))
            sed -i "s|client_max_body_size .*|client_max_body_size ${SET_MAXBODYSIZE}m;|" /usr/local/nginx/conf/nginx.conf
            nginxfix_count=$(($nginxfix_count+1))
        fi
      fi
    fi
    if [[ "$nginxfix_count" -ge '1' ]]; then
      cmservice_if_enabled nginx restart >/dev/null 2>&1
    fi
  fi
}

disablelogs() {
  # access and error log in nginx.conf are not needed so disable them
  if [[ -f /usr/local/nginx/conf/nginx.conf && -z "$(grep 'access_log  off' /usr/local/nginx/conf/nginx.conf)" ]]; then
    sed -i 's|^access_log .*|access_log  off;|' /usr/local/nginx/conf/nginx.conf
    sed -i 's|^#access_log .*|access_log  off;|' /usr/local/nginx/conf/nginx.conf
  elif [[ -f /usr/local/nginx/conf/nginx.conf && "$(grep '#error_log' /usr/local/nginx/conf/nginx.conf)" ]]; then
    sed -i 's|^access_log .*|access_log  off;|' /usr/local/nginx/conf/nginx.conf
    sed -i 's|^#access_log .*|access_log  off;|' /usr/local/nginx/conf/nginx.conf
    sed -i 's|^#error_log   logs\/error.log|error_log   logs\/error.log|' /usr/local/nginx/conf/nginx.conf
  fi
}

varnishfour_setup() {
  if [[ "$VARNISHREPO_DISABLE" = [nN] ]]; then
    if [ -f /etc/yum.repos.d/varnish-4.1.repo ]; then
        rm -rf /etc/yum.repos.d/varnish-4.1.repo
        # yum -q clean all
    fi
    if [ -f /etc/yum.repos.d/varnish-4.1.OLD ]; then
        rm -rf /etc/yum.repos.d/varnish-4.1.OLD
    fi
    if [ ! -f "$VARNISH_REPOFILE" ]; then
      os=centos
      if [[ "$CENTOS_EIGHT" -eq '8' ]]; then
          dist=8
      elif [[ "$CENTOS_SEVEN" -eq '7' ]]; then
          dist=7
      else
          dist=6
      fi
      yum_repo_path=$VARNISH_REPOFILE
      yum_repo_config_url="https://packagecloud.io/install/repositories/varnishcache/varnish41/config_file.repo?os=${os}&dist=${dist}&source=script"
      if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_SIX" -eq '6' ]]; then
          curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "${yum_repo_config_url}" | grep -qE '^HTTP/.* 200'
          VARNISHFOUR_CURLCHECK=$?
          if [[ "$VARNISHFOUR_CURLCHECK" = '0' ]]; then
            echo "update varnish cache 4.1 yum repo config"
            curl -${ipv_forceopt}sSf "${yum_repo_config_url}" > $yum_repo_path
            # yum -q makecache -y --disablerepo='*' --enablerepo='varnishcache_varnish41'
            if [ -f /etc/yum.repos.d/varnish-4.1.repo ]; then
                rm -rf /etc/yum.repos.d/varnish-4.1.repo
            fi
            if [ -f /etc/yum.repos.d/varnish-4.1.OLD ]; then
                rm -rf /etc/yum.repos.d/varnish-4.1.OLD
            fi
            if [[ "$(rpm -ql varnish-release | grep -o 'not installed' >/dev/null 2>&1; echo $?)" -eq '1' ]]; then
              yum -q -y update varnish-release
            else
              yum repolist varnishcache_varnish41
            fi
            echo
            echo "updated varnish cache 4.1 yum repo config"
          else
            echo
            echo "curl error: skip varnish cache 4.1 yum repo config"
          fi
      fi
    fi
  fi
}

percona_telemetry_disable() {
  # percona-release enable tools also enables its telemetry repo; new installs
  # disable it in inc/downloads_centos*.inc, this covers existing EL8+ servers
  local repo=/etc/yum.repos.d/percona-telemetry-release.repo
  if [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]] && [ -f "$repo" ]; then
    if awk '/^\[telemetry-release-x86_64\]/ {f=1; next} /^\[/ {f=0} f && /^enabled[[:space:]]*=[[:space:]]*1/ {e=1} END {exit !e}' "$repo"; then
      dnf config-manager --set-disabled telemetry-release-x86_64 >/dev/null 2>&1
    fi
  fi
}

libc_fix() {
  # https://community.centminmod.com/posts/52555/
  # EL7 only. On EL8+ tools/php-libs-versionlock.sh (centmin.sh menu 5) locks
  # libc-client and uw-imap-devel once the PHP imap extension links them; a
  # lock added here would keep menu 5 from ever updating them. libc_fix runs
  # only when INITIALINSTALL is not y, so the EL8/EL9 install-time branches
  # and the later EL8/EL9 repairs they shadowed that were here never ran.
  if [[ "$CENTOS_SEVEN" -eq '7' && ! -f /etc/yum/pluginconf.d/versionlock.conf && "$(rpm -qa libc-client)" = 'libc-client-2007f-16.el7.x86_64' ]]; then
    yum -y -q install yum-plugin-versionlock
    yum versionlock libc-client uw-imap-devel -q >/dev/null 2>&1
  elif [[ "$CENTOS_SEVEN" -eq '7' && ! -f /etc/yum/pluginconf.d/versionlock.conf && "$(rpm -qa libc-client)" != 'libc-client-2007f-16.el7.x86_64' ]]; then
    INIT_DIR=$(echo $PWD)
    cd /svr-setup
    wget -q ${LOCALCENTMINMOD_MIRROR}/centminmodparts/uw-imap/libc-client-2007f-16.el7.x86_64.rpm
    wget -q ${LOCALCENTMINMOD_MIRROR}/centminmodparts/uw-imap/uw-imap-devel-2007f-16.el7.x86_64.rpm
    yum -y -q remove libc-client
    yum -y -q localinstall libc-client-2007f-16.el7.x86_64.rpm uw-imap-devel-2007f-16.el7.x86_64.rpm
    yum -y -q install yum-plugin-versionlock
    yum versionlock libc-client uw-imap-devel -q >/dev/null 2>&1
    cd "$INIT_DIR"
  elif [[ "$CENTOS_SEVEN" -eq '7' && -f /etc/yum/pluginconf.d/versionlock.conf && "$(rpm -qa libc-client)" != 'libc-client-2007f-16.el7.x86_64' ]]; then
    INIT_DIR=$(echo $PWD)
    cd /svr-setup
    wget -q ${LOCALCENTMINMOD_MIRROR}/centminmodparts/uw-imap/libc-client-2007f-16.el7.x86_64.rpm
    wget -q ${LOCALCENTMINMOD_MIRROR}/centminmodparts/uw-imap/uw-imap-devel-2007f-16.el7.x86_64.rpm
    yum versionlock delete libc-client uw-imap-devel -q >/dev/null 2>&1
    yum -y -q remove libc-client
    yum -y -q localinstall libc-client-2007f-16.el7.x86_64.rpm uw-imap-devel-2007f-16.el7.x86_64.rpm
    yum versionlock libc-client uw-imap-devel -q >/dev/null 2>&1
    cd "$INIT_DIR" 
  fi
}

cityfan_fix() {
  if [[ -f /etc/yum.repos.d/city-fan.org.repo && ! $(grep libtidy /etc/yum.repos.d/city-fan.org.repo) ]]; then
    sed -i 's|^gpgkey=.*|&\nexcludes=libtidy libtidy-devel|' /etc/yum.repos.d/city-fan.org.repo
  fi
}

update_initphpfpm() {
  if [[ "$CENTOS_SEVEN" = '7' ]] && [[ -f /etc/init.d/php-fpm && "$(grep -qw 'configtest' /etc/init.d/php-fpm >/dev/null 2>&1; echo $?)" != '0' ]]; then
    \cp -f "${SCRIPT_DIR}/init/php-fpm" /etc/init.d/php-fpm
    chmod +x /etc/init.d/php-fpm
    if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
      systemctl daemon-reload
    fi
  fi
  if [ ! -f /usr/bin/fpmconfigtest ]; then
    echo "/etc/init.d/php-fpm configtest" >/usr/bin/fpmconfigtest ; chmod 700 /usr/bin/fpmconfigtest
  fi
}

update_phpfpmconfg() {
  if [[ -f /usr/local/etc/php-fpm.conf && "$(grep -qw '\[global\]' /usr/local/etc/php-fpm.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
    sed -i '1i[global]' /usr/local/etc/php-fpm.conf
  fi
}

update_cmdshortcuts() {
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/ngxstop ]]; then
    if [[ "$SWITCH_NGINX_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/npstop)" ]]; then
      sed -i 's|service nginx stop;service php-fpm stop|\/etc\/init.d\/nginx stop;\/etc\/init.d\/php-fpm stop|' /usr/bin/npstop
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/npstart ]]; then
    if [[ "$SWITCH_NGINX_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/npstart)" ]]; then
      sed -i 's|service nginx start;service php-fpm start|\/etc\/init.d\/nginx start;\/etc\/init.d\/php-fpm start|' /usr/bin/npstart
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/nprestart ]]; then
    if [[ "$SWITCH_NGINX_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/nprestart)" ]]; then
      sed -i 's|service nginx restart;systemctl restart php-fpm|\/etc\/init.d\/nginx restart;\/etc\/init.d\/php-fpm restart|' /usr/bin/nprestart
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/npreload ]]; then
    if [[ "$SWITCH_NGINX_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/npreload)" ]]; then
      sed -i 's|service nginx reload;service php-fpm reload|\/etc\/init.d\/nginx reload;\/etc\/init.d\/php-fpm reload|' /usr/bin/npreload
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/ngxstop ]]; then
    if [[ "$SWITCH_NGINX_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/ngxstop)" ]]; then
      sed -i 's|service nginx stop|\/etc\/init.d\/nginx stop|' /usr/bin/ngxstop
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/ngxstart ]]; then
    if [[ "$SWITCH_NGINX_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/ngxstart)" ]]; then
      sed -i 's|service nginx start|\/etc\/init.d\/nginx start|' /usr/bin/ngxstart
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/ngxrestart ]]; then
    if [[ "$SWITCH_NGINX_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/ngxrestart)" ]]; then
      sed -i 's|service nginx restart|\/etc\/init.d\/nginx restart|' /usr/bin/ngxrestart
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/ngxreload ]]; then
    if [[ "$SWITCH_NGINX_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/ngxreload)" ]]; then
      sed -i 's|service nginx reload|\/etc\/init.d\/nginx reload|' /usr/bin/ngxreload
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/fpmstop ]]; then
    if [[ "$SWITCH_PHPFPM_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/fpmstop)" ]]; then
      sed -i 's|service php-fpm stop|\/etc\/init.d\/php-fpm stop|' /usr/bin/fpmstop
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/fpmstart ]]; then
    if [[ "$SWITCH_PHPFPM_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/fpmstart)" ]]; then
      sed -i 's|service php-fpm start|\/etc\/init.d\/php-fpm start|' /usr/bin/fpmstart
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/fpmrestart ]]; then
    if [[ "$SWITCH_PHPFPM_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/fpmrestart)" ]]; then
      sed -i 's|systemctl restart php-fpm|\/etc\/init.d\/php-fpm restart|' /usr/bin/fpmrestart
    fi
  fi
  if [[ "$CENTOS_SEVEN" = '7' && -f /usr/bin/fpmreload ]]; then
    if [[ "$SWITCH_PHPFPM_SYSTEMD" != [yY] && "$(grep 'service' /usr/bin/fpmreload)" ]]; then
      sed -i 's|service php-fpm reload|\/etc\/init.d\/php-fpm reload|' /usr/bin/fpmreload
    fi
  fi
  if [ -f /usr/bin/memcachedstop ]; then
    if [[ "$(grep 'service' /usr/bin/memcachedstop)" ]]; then
      sed -i 's|service memcached stop|\/etc\/init.d\/memcached stop|' /usr/bin/memcachedstop
    fi
  fi
  if [ -f /usr/bin/memcachedstart ]; then
    if [[ "$(grep 'service' /usr/bin/memcachedstart)" ]]; then
      sed -i 's|service memcached start|\/etc\/init.d\/memcached start|' /usr/bin/memcachedstart
    fi
  fi
  if [ -f /usr/bin/memcachedrestart ]; then
    if [[ "$(grep 'service' /usr/bin/memcachedrestart)" ]]; then
      sed -i 's|service memcached restart|\/etc\/init.d\/memcached restart|' /usr/bin/memcachedrestart
    fi
  fi
  if [[ "$INITIALINSTALL" != [yY] && ! -f /usr/bin/customconfig ]]; then
    shortcutsinstall
  fi
}

update_nginxconf() {
  if [[ -f /usr/local/nginx/conf/nginx.conf && "$NGINX_ALLOWOVERRIDE" = [yY] ]]; then
    NGX_KEEPALIVEREQUESTS=$(grep -w 'keepalive_requests' /usr/local/nginx/conf/nginx.conf | column -t| tr -s " " | sed -e 's|;||g' | awk '{print $2}' | grep -v 'keepalive_requests'| head -n1)
    NGX_KT=$(grep -w 'keepalive_timeout' /usr/local/nginx/conf/nginx.conf | column -t| tr -s " " | sed -e 's|;||g' | awk '{print $2}'| grep -v keep| head -n1)
    # adjust to new default higher values only if previous defaults are detected
    # do not adjust if end user has changed values from previous defaults
    if [[ "$NGX_KEEPALIVEREQUESTS" -eq '500' ]]; then
      sed -i 's|keepalive_requests .*|keepalive_requests  5000;|' /usr/local/nginx/conf/nginx.conf
    fi
    if [[ "$NGX_KEEPALIVEREQUESTS" -eq '1000' ]]; then
      sed -i 's|keepalive_requests .*|keepalive_requests  5000;|' /usr/local/nginx/conf/nginx.conf
    fi
    if [[ "$NGX_KEEPALIVEREQUESTS" -eq '5000' ]]; then
      # http://hg.nginx.org/nginx/rev/f790816a0e87
      sed -i 's|keepalive_requests .*|keepalive_requests  50000;|' /usr/local/nginx/conf/nginx.conf
    fi
    if [[ "$NGX_KEEPALIVEREQUESTS" -eq '50000' ]]; then
      # http://hg.nginx.org/nginx/rev/f790816a0e87
      sed -i 's|keepalive_requests .*|keepalive_requests  100000;|' /usr/local/nginx/conf/nginx.conf
    fi
    # 300000 preallocated ~126 MiB of connection slots per worker; 65536 is ~27 MiB.
    # Only an uncommented line still at a previous default changes; the rest of
    # that line, commented lines and custom values are kept.
    local ngx_wrkcon_old='^([[:space:]]*)worker_connections[[:space:]]+(4096|10000|50000|80000|100000|300000);'
    if grep -qE "$ngx_wrkcon_old" /usr/local/nginx/conf/nginx.conf; then
      sed -i --follow-symlinks -E "s/${ngx_wrkcon_old}/\1worker_connections  65536;/" /usr/local/nginx/conf/nginx.conf
    fi
    if [[ "$(echo $NGX_KT | grep -o 's')" = 's' ]]; then
      NGX_KT=$(echo $NGX_KT | sed -e 's|s||g')
    fi
    if [[ "$NGX_KT" = '8s' ]]; then
      sed -i 's|keepalive_timeout .*|keepalive_timeout  10s;|' /usr/local/nginx/conf/nginx.conf
    fi
  fi
}

# On every centmin.sh / centmin-cli.sh start, move conf.d vhosts still on an old
# ssl_buffer_size default (1369, or 4k from 060bdd8b) to 16k, the same change
# nginx upgrades make (nginx_sslbuffer_default_update). Only uncommented lines
# in regular files change; symlinks, comments and custom values are left alone.
# Runs only when nginx -t passes first; the changed vhosts are backed up and
# restored if nginx -t fails afterwards. Like the worker_connections update in
# update_nginxconf, the new value takes effect at the next nginx reload or
# restart. NGINX_ALLOWOVERRIDE='n' skips it. Silent once nothing matches.
update_nginx_sslbuffer() {
  [[ "$NGINX_ALLOWOVERRIDE" = [yY] && -d /usr/local/nginx/conf/conf.d ]] || return 0
  command -v nginx >/dev/null 2>&1 || return 0
  local re='^[[:space:]]*ssl_buffer_size[[:space:]]+(1369|4k);' v bak left='' files=()
  for v in /usr/local/nginx/conf/conf.d/*.conf; do
    [[ -f "$v" && ! -L "$v" ]] && grep -qE "$re" "$v" && files+=("$v")
  done
  [[ "${#files[@]}" -gt 0 ]] || return 0
  if ! nginx -t >/dev/null 2>&1; then
    echo "nginx -t fails before any change: ssl_buffer_size 1369/4k -> 16k update skipped"
    return 0
  fi
  bak="${CENTMINLOGDIR:-/root/centminlogs}/sslbuffer-update-$(date +%d%m%y-%H%M%S)-$BASHPID"
  mkdir -p "$bak" && cp -a "${files[@]}" "$bak/" || return 0
  for v in "${files[@]}"; do
    sed -i -E 's/^([[:space:]]*)ssl_buffer_size[[:space:]]+(1369|4k);/\1ssl_buffer_size 16k;/' "$v" \
      && echo "ssl_buffer_size 1369/4k -> 16k: $v"
  done
  if nginx -t >/dev/null 2>&1; then
    rm -rf "$bak"
    echo "ssl_buffer_size 16k applies at the next nginx reload (ngxreload) or restart"
  else
    for v in "${files[@]}"; do
      ! cmp -s "$bak/${v##*/}" "$v" || continue
      # only a file that is still as this update left it. Another program can have changed it since
      if sed -E 's/^([[:space:]]*)ssl_buffer_size[[:space:]]+(1369|4k);/\1ssl_buffer_size 16k;/' "$bak/${v##*/}" | cmp -s - "$v"; then
        cp -a "$bak/${v##*/}" "$v"
      else
        echo "not restored, because it was changed meanwhile: $v"
        left=' except those named above'
      fi
    done
    echo "WARNING: nginx -t failed after the ssl_buffer_size update; vhosts restored${left} (copies in $bak)"
  fi
  return 0
}

# NetworkManager sets disable_ipv6 = 0 again for every connection that has IPv6
# configured, at boot or when the connection starts, so sysctl alone does not last
# off = disable IPv6 in every connection and save its IPv6 settings
# on = put the saved settings back, they apply from the next reboot
nm_ipv6_connections() {
  local saved='/etc/centminmod/nm-ipv6-saved.conf' external uuid prop value args
  if [[ "$1" = 'off' ]] && pgrep -x NetworkManager >/dev/null 2>&1; then
    # leave interfaces NetworkManager only watches, like docker0: connected (externally)
    external="$(LC_ALL=C nmcli -t -f STATE,CON-UUID dev status 2>/dev/null | awk -F: '/externally/ {print $2}')"
    for uuid in $(nmcli -t -f UUID,TYPE con show 2>/dev/null | awk -F: '$2 != "loopback" {print $1}' | grep -vxF "${external:-none}"); do
      value="$(nmcli -g ipv6.method con show uuid "$uuid" 2>/dev/null)"
      [[ -z "$value" || "$value" = 'disabled' || "$value" = 'ignore' ]] && continue
      [ -f "$saved" ] && sed -i "/^${uuid}|/d" "$saved"
      for prop in addresses gateway routes dns dns-search method; do
        echo "${uuid}|ipv6.${prop}|$(nmcli -e no -g "ipv6.${prop}" con show uuid "$uuid" 2>/dev/null)" >> "$saved"
      done
      if nmcli con mod uuid "$uuid" ipv6.addresses '' ipv6.gateway '' ipv6.routes '' ipv6.dns '' ipv6.dns-search '' ipv6.method disabled >/dev/null 2>&1; then
        echo "IPv6 disabled in NetworkManager connection $uuid (old settings saved in $saved)"
      else
        sed -i "/^${uuid}|/d" "$saved"
      fi
    done
  elif [[ "$1" = 'on' && -s "$saved" ]] && pgrep -x NetworkManager >/dev/null 2>&1; then
    for uuid in $(awk -F'|' '!seen[$1]++ {print $1}' "$saved"); do
      # leave a connection that was changed by hand since then
      if [[ "$(nmcli -g ipv6.method con show uuid "$uuid" 2>/dev/null)" = 'disabled' ]]; then
        args=()
        while IFS='|' read -r _ prop value; do
          args+=("$prop" "$value")
        done < <(grep "^${uuid}|" "$saved")
        nmcli con mod uuid "$uuid" "${args[@]}" >/dev/null 2>&1 || continue
        echo "IPv6 settings restored in NetworkManager connection $uuid: reboot to apply them"
      fi
      sed -i "/^${uuid}|/d" "$saved"
    done
    [ -s "$saved" ] || rm -f "$saved"
  fi
}

# CSF IPV6 value while system IPv6 is disabled: keep filtering IPv6 (1) when
# NetworkManager runs, as it can turn IPv6 back on later, or when an IPv6
# address other than loopback is still there
csf_ipv6_when_disabled() {
  if pgrep -x NetworkManager >/dev/null 2>&1 || grep -qsv ' lo$' /proc/net/if_inet6; then
    echo 1
  else
    echo 0
  fi
}

checkipvsix() {
  # set via persistent config file at
  # /etc/centminmod/custom_config.inc as outlined on 
  # official site at 
  # https://centminmod.com/upgrade.html#persistent to
  # override defaults
  # disable system IPv6 support
  # https://wiki.centos.org/FAQ/CentOS7#head-8984faf811faccca74c7bcdd74de7467f2fcd8ee
  if [[ "$DISABLE_IPVSIX" = [yY] ]]; then
    if [[ -d /etc/postfix && "$(grep -w 'inet_protocols' /etc/postfix/main.cf | grep -w 'all')" ]]; then
      postconf -e 'inet_protocols = ipv4'
      restartpostfix='y'
    fi
    if [[ "$(cat /proc/sys/net/ipv6/conf/all/disable_ipv6)" -eq '0' ]]; then
      DETECH_CHANGES='y'
    fi
    if [[ ! "$(grep -w 'net.ipv6.conf.all.disable_ipv6' /etc/sysctl.conf)" ]]; then
      echo 'net.ipv6.conf.all.disable_ipv6 = 1' >> /etc/sysctl.conf
      sysctl -w net.ipv6.conf.all.disable_ipv6=1 >/dev/null 2>&1
    elif [[ "$(grep -w 'net.ipv6.conf.all.disable_ipv6' /etc/sysctl.conf)" ]]; then
      sed -i 's|net.ipv6.conf.all.disable_ipv6 = .*|net.ipv6.conf.all.disable_ipv6 = 1|' /etc/sysctl.conf
      sysctl -w net.ipv6.conf.all.disable_ipv6=1 >/dev/null 2>&1
    fi
    if [[ ! "$(grep -w 'net.ipv6.conf.default.disable_ipv6' /etc/sysctl.conf)" ]]; then
      echo 'net.ipv6.conf.default.disable_ipv6 = 1' >> /etc/sysctl.conf
      sysctl -w net.ipv6.conf.default.disable_ipv6=1 >/dev/null 2>&1
    elif [[ "$(grep -w 'net.ipv6.conf.default.disable_ipv6' /etc/sysctl.conf)" ]]; then
      sed -i 's|net.ipv6.conf.default.disable_ipv6 = .*|net.ipv6.conf.default.disable_ipv6 = 1|' /etc/sysctl.conf
      sysctl -w net.ipv6.conf.default.disable_ipv6=1 >/dev/null 2>&1
    fi
    nm_ipv6_connections off
    if [[ "$restartpostfix" = [yY] ]]; then
      service postfix restart >/dev/null 2>&1
    fi
    # address centos 7.4+ rpcbind failure to start if IPv6 is disabled
    # https://community.centminmod.com/threads/13353/
    if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ -f /usr/lib/systemd/system/rpcbind.socket && "$(systemctl is-active rpcbind.socket -q; echo $?)" -eq '0' ]]; then
      # rpcbind.socket is active so needs restart
      mkdir -p /etc/systemd/system/rpcbind.socket.d
cat > "/etc/systemd/system/rpcbind.socket.d/no-ipv6.conf" <<ROF
[Socket]
ListenStream=
ListenStream=0.0.0.0:111
ListenStream=/var/run/rpcbind.sock
ROF
      systemctl daemon-reload -q
      systemctl stop rpcbind.socket rpcbind.service -q
      systemctl start rpcbind.socket rpcbind.service -q
    elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ -f /usr/lib/systemd/system/rpcbind.socket && "$(systemctl is-active rpcbind.socket -q; echo $?)" -ne '0' ]]; then
      # rpcbind.socket is not active so does not needs restart
      mkdir -p /etc/systemd/system/rpcbind.socket.d
cat > "/etc/systemd/system/rpcbind.socket.d/no-ipv6.conf" <<ROF
[Socket]
ListenStream=
ListenStream=0.0.0.0:111
ListenStream=/var/run/rpcbind.sock
ROF
      systemctl daemon-reload -q
      systemctl stop rpcbind.socket rpcbind.service -q
      systemctl start rpcbind.socket rpcbind.service -q
    fi
  elif [[ "$DISABLE_IPVSIX" != [yY] ]]; then
    # match postfixsetup(): keep postfix IPv4-only unless FORCE_IPVFOUR='n'
    if [[ "$FORCE_IPVFOUR" = [nN] && -d /etc/postfix && "$(grep -w 'inet_protocols' /etc/postfix/main.cf | grep -w 'ipv4')" ]]; then
      postconf -e 'inet_protocols = all'
      restartpostfix='y'
    fi
    if [[ "$(cat /proc/sys/net/ipv6/conf/all/disable_ipv6)" -eq '1' ]]; then
      DETECH_CHANGES='y'
    elif [[ "$(cat /proc/sys/net/ipv6/conf/all/disable_ipv6)" -eq '0' ]]; then
      DETECH_CHANGES='n'
    fi
    if [[ "$DETECH_CHANGES" = [nN] && ! "$(grep -w 'net.ipv6.conf.all.disable_ipv6' /etc/sysctl.conf)" ]]; then
      echo 'net.ipv6.conf.all.disable_ipv6 = 0' >> /etc/sysctl.conf
      sysctl -w net.ipv6.conf.all.disable_ipv6=0 >/dev/null 2>&1
    elif [[ "$DETECH_CHANGES" = [yY] && "$(grep -w 'net.ipv6.conf.all.disable_ipv6' /etc/sysctl.conf)" ]]; then
      sed -i 's|net.ipv6.conf.all.disable_ipv6 = .*|net.ipv6.conf.all.disable_ipv6 = 0|' /etc/sysctl.conf
      sysctl -w net.ipv6.conf.all.disable_ipv6=0 >/dev/null 2>&1
    fi
    if [[ "$DETECH_CHANGES" = [nN] && ! "$(grep -w 'net.ipv6.conf.default.disable_ipv6' /etc/sysctl.conf)" ]]; then
      echo 'net.ipv6.conf.default.disable_ipv6 = 0' >> /etc/sysctl.conf
      sysctl -w net.ipv6.conf.default.disable_ipv6=0 >/dev/null 2>&1
    elif [[ "$DETECH_CHANGES" = [yY] && "$(grep -w 'net.ipv6.conf.default.disable_ipv6' /etc/sysctl.conf)" ]]; then
      sed -i 's|net.ipv6.conf.default.disable_ipv6 = .*|net.ipv6.conf.default.disable_ipv6 = 0|' /etc/sysctl.conf
      sysctl -w net.ipv6.conf.default.disable_ipv6=0 >/dev/null 2>&1
    fi
    nm_ipv6_connections on
    if [[ "$restartpostfix" = [yY] ]]; then
      service postfix restart >/dev/null 2>&1
    fi
    # address centos 7.4+ rpcbind failure to start if IPv6 is disabled
    # https://community.centminmod.com/threads/13353/
    if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ -f /usr/lib/systemd/system/rpcbind.socket && "$(systemctl is-active rpcbind.socket -q; echo $?)" -eq '0' ]]; then
      # rpcbind.socket is active so needs restart
      if [ -f /etc/systemd/system/rpcbind.socket.d/no-ipv6.conf ]; then
        rm -rf /etc/systemd/system/rpcbind.socket.d/no-ipv6.conf
      fi
      systemctl daemon-reload -q
      systemctl stop rpcbind.socket rpcbind.service -q
      systemctl start rpcbind.socket rpcbind.service -q
    elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ -f /usr/lib/systemd/system/rpcbind.socket && "$(systemctl is-active rpcbind.socket -q; echo $?)" -ne '0' ]]; then
      # rpcbind.socket is not active so does not needs restart
      if [ -f /etc/systemd/system/rpcbind.socket.d/no-ipv6.conf ]; then
        rm -rf /etc/systemd/system/rpcbind.socket.d/no-ipv6.conf
      fi
      systemctl daemon-reload -q
      systemctl stop rpcbind.socket rpcbind.service -q
      systemctl start rpcbind.socket rpcbind.service -q
    fi
  fi
  if [[ -f /etc/csf/csf.conf && -f /etc/sysconfig/network && "$(awk -F "=" '/NETWORKING_IPV6/ {print $2}' /etc/sysconfig/network | grep 'yes' >/dev/null 2>&1; echo $?)" = '0' ]] && [[ "$(cat /proc/sys/net/ipv6/conf/all/disable_ipv6)" -eq '0' && "$(cat /proc/sys/net/ipv6/conf/default/disable_ipv6)" -eq '0' ]]; then
    # ensure CSF Firewall has IPV6 = '1' enabled if system has IPv6 networking configured
    if [[ ! "$(grep 'IPV6 = "1"' /etc/csf/csf.conf)" ]]; then
      sed -i "s|^IPV6 = .*|IPV6 = \"1\"|" /etc/csf/csf.conf
      csf -ra >/dev/null 2>&1
      NGINX_IPV='y'     # for nginx < 1.11.5 IPV6 support
    fi
  elif [[ -f /etc/csf/csf.conf && -f /etc/sysconfig/network && "$(awk -F "=" '/NETWORKING_IPV6/ {print $2}' /etc/sysconfig/network | grep 'yes' >/dev/null 2>&1; echo $?)" != '0' ]] && [[ "$(cat /proc/sys/net/ipv6/conf/all/disable_ipv6)" -eq '1' && "$(cat /proc/sys/net/ipv6/conf/default/disable_ipv6)" -eq '1' ]]; then
    local csf_ipv6="$(csf_ipv6_when_disabled)"
    if [[ ! "$(grep "IPV6 = \"${csf_ipv6}\"" /etc/csf/csf.conf)" ]]; then
      sed -i "s|^IPV6 = .*|IPV6 = \"${csf_ipv6}\"|" /etc/csf/csf.conf
      csf -ra >/dev/null 2>&1
    fi
  elif [[ "$(cat /proc/sys/net/ipv6/conf/all/disable_ipv6)" -eq '0' && "$(cat /proc/sys/net/ipv6/conf/default/disable_ipv6)" -eq '0' ]]; then
    # ensure CSF Firewall has IPV6 = '1' enabled if system has IPv6 networking configured
    if [[ ! "$(grep 'IPV6 = "1"' /etc/csf/csf.conf)" ]]; then
      sed -i "s|^IPV6 = .*|IPV6 = \"1\"|" /etc/csf/csf.conf
      csf -ra >/dev/null 2>&1
      NGINX_IPV='y'     # for nginx < 1.11.5 IPV6 support
    fi
  elif [[ "$(cat /proc/sys/net/ipv6/conf/all/disable_ipv6)" -eq '1' && "$(cat /proc/sys/net/ipv6/conf/default/disable_ipv6)" -eq '1' ]]; then
    local csf_ipv6="$(csf_ipv6_when_disabled)"
    if [[ ! "$(grep "IPV6 = \"${csf_ipv6}\"" /etc/csf/csf.conf)" ]]; then
      sed -i "s|^IPV6 = .*|IPV6 = \"${csf_ipv6}\"|" /etc/csf/csf.conf
      csf -ra >/dev/null 2>&1
    fi
  fi
  if [[ "$DETECH_CHANGES" = [yY] ]]; then
    service network restart >/dev/null 2>&1
  fi
}

checkwoff() {
  if [[ -f /usr/local/nginx/conf/mime.types && -z "$(grep woff2 /usr/local/nginx/conf/mime.types)" ]] || [[ -f /usr/local/nginx/conf/mime.types && -z "$(grep otf /usr/local/nginx/conf/mime.types)" ]]; then
    # check for woff2 and ott mime type support in nginx https://github.com/centminmod/centminmod/issues/60
    mimefix 1
  fi
}

nano_highlight() {
  # enable nano editor syntax highlighing
  if [ -f /etc/nanorc ]; then
    if [[ -z "$(grep '^include' /etc/nanorc)" && "$(grep '^# include' /etc/nanorc)" ]]; then
      sed -i 's|^# include|include|g' /etc/nanorc
    fi
  fi
}

fixwp_updater() {
  # auto correct bug
  # https://community.centminmod.com/posts/44969/
  if [ -d /root/tools ]; then
    for f in $(find /root/tools/ -type f -name "wp_updater_*"); do grep -w 'pure-pw' $f && sed -i "/pure-pw/d" $f; done
  fi

  # auto fix wp_updater cronjobs code only if 23rd line of file has expected bug
  # and file has exactly 36 lines of code (to prevent messing up customized files)
  # part 1 fix outlined at https://community.centminmod.com/threads/15123/
  if [ -d /root/tools ]; then
    find /root/tools -type f -name "wp_updater_*.sh" | while read w; do
      if [[ "$(sed -n '23'p "$w" | grep 'if \[\[ -f .wpcli-status && ! "" \]\]; then')" && "$(wc -l < "$w")" -eq '36' ]]; then
        echo
        echo "updating wp updater code for $w"
        echo "https://community.centminmod.com/threads/15123/"
        DT=$(date +"%d%m%y-%H%M%S")
        echo "cp -a "$w" "${w}.backup-$DT""
        cp -a "$w" "${w}.backup-$DT"
        sed -i "s| \"\"| \"\$(grep -w 'Plugin already updated' .wpcli-status)\"|" "$w"
        cat "$w" | grep wpcli-status | grep then
      fi
    done
  fi

  # fix wp_updater opcache reload bug - nginx reload doesn't clear opcache
  # opcache lives in php-fpm workers, so php-fpm reload is needed
  if [ -d /root/tools ]; then
    find /root/tools -type f -name "wp_updater_*.sh" | while read w; do
      if grep -q 'service nginx reload' "$w"; then
        sed -i 's|service nginx reload|service php-fpm reload|g' "$w"
        sed -i 's|skipping nginx reload|skipping php-fpm reload|g' "$w"
        sed -i 's|only do nginx + php-fpm restarts|only do php-fpm reload|g' "$w"
      fi
    done
  fi

  # EL9+ minimal installs lack the service(8) wrapper, so scripts generated by
  # older menu 22 code run the init.d script when one exists (as service did)
  # and systemctl otherwise. Also fix the wp_uninstall scripts' #/bin/bash typo
  if [ -d /root/tools ]; then
    find /root/tools -type f -name "wp_updater_*.sh" | while read w; do
      if grep -q '^[[:space:]]*service php-fpm reload$' "$w"; then
        echo "updating php-fpm reload for EL9+ in $w"
        sed -i 's|^\([[:space:]]*\)service php-fpm reload$|\1if [ -x /etc/init.d/php-fpm ]; then\n\1  /etc/init.d/php-fpm reload\n\1else\n\1  systemctl reload php-fpm\n\1fi|' "$w"
      fi
    done
    find /root/tools -type f -name "wp_uninstall_*.sh" | while read u; do
      if [[ "$(head -n1 "$u")" = '#/bin/bash' ]]; then
        sed -i '1s|^#/bin/bash$|#!/bin/bash|' "$u"
      fi
      if grep -q '^service nginx restart$' "$u"; then
        echo "updating nginx restart for EL9+ in $u"
        sed -i 's|^service nginx restart$|if [ -x /etc/init.d/nginx ]; then\n  /etc/init.d/nginx restart\nelse\n  systemctl restart nginx\nfi|' "$u"
      fi
      wp_uninstall_vhostcheck "$u"
    done
  fi
}

wp_uninstall_vhostcheck() {
  # make a /root/tools/wp_uninstall_${vhostname}.sh script stop before its first
  # rm when another vhost still uses the site's files, i.e. a renamed site, and
  # test the nginx config before the restart. Also called for new scripts
  local u=$1 site tmp
  site=${u##*/wp_uninstall_}
  site=${site%.sh}
  if grep -q 'still use files of' "$u" || ! grep -qxF "rm -rf /home/nginx/domains/${site}" "$u"; then
    return
  fi
  tmp=$(mktemp "${u%/*}/.wp_uninstall.XXXXXX") || return
  if vhostcheck="others=\$(grep -lE '^[^#]*(/home/nginx/domains/|/usr/local/nginx/conf/(ssl|wpincludes)/)${site//./[.]}([^A-Za-z0-9._-]|\$)' /usr/local/nginx/conf/conf.d/*.conf /usr/local/nginx/conf/ssl/*/*.crt.key.conf 2>/dev/null | grep -vE '/${site//./[.]}(/[^/]*|([.]ssl)?[.]conf)\$')
if [[ \"\$others\" ]]; then
  echo \"Nothing was removed. These nginx config files still use files of ${site}:\"
  echo \"\$others\"
  exit 1
fi" nginxtest='if ! /usr/local/sbin/nginx -t; then
  echo "nginx config test failed, nginx was not restarted. Fix the error above, then restart nginx"
  exit 1
fi' awk '
    !a && /^rm -rf / {print ENVIRON["vhostcheck"]; a=1}
    !b && $0 == "if [ -x /etc/init.d/nginx ]; then" {print ENVIRON["nginxtest"]; b=1}
    {print}
    END {exit !(a && b)}' "$u" > "$tmp" && bash -n "$tmp" && chmod --reference="$u" "$tmp" && mv -f "$tmp" "$u"; then
    echo "added vhost and nginx config checks to $u"
  else
    rm -f "$tmp"
  fi
}

fixlshw_rpmforge() {
  # prefer lshw from centos repo instead of rpmforge
  if [[ -f /etc/yum.repos.d/rpmforge.repo && "$(grep '^exclude=' /etc/yum.repos.d/rpmforge.repo | grep lshw > /dev/null 2>&1; echo $?)" = '1' ]]; then
    if [[ "$(grep '^exclude=' /etc/yum.repos.d/rpmforge.repo > /dev/null 2>&1; echo $?)" = '0' ]]; then
    NEW_LSHWEXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/rpmforge.repo) lshw")
    sed -i "s|^exclude=.*|$NEW_LSHWEXCLUDES|" /etc/yum.repos.d/rpmforge.repo
    # yum -y swap -- remove lshw -- install lshw --disablerepo=rpmforge
    fi
  fi
}

fixnoarch_percona() {
  if [[ "$CENTOS_SEVEN" = '7' && "$(yum-config-manager percona-release-noarch | awk '/enabled = / {print $3}')" != 'False' ]]; then
    yum-config-manager --disable percona-release-noarch >/dev/null 2>&1
  fi
}

fixsysbench_percona() {
  # prevent sysbench install via percona-release yum repo
  if [[ -f /etc/yum.repos.d/percona-release.repo && "$(grep '^exclude=' /etc/yum.repos.d/percona-release.repo | grep sysbench > /dev/null 2>&1; echo $?)" = '1' ]]; then
    if [[ "$(grep '^exclude=' /etc/yum.repos.d/percona-release.repo > /dev/null 2>&1; echo $?)" = '0' ]]; then
    NEW_SYSBENCH_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/percona-release.repo) sysbench")
    sed -i "s|^exclude=.*|$NEW_SYSBENCH_EXCLUDES|" /etc/yum.repos.d/percona-release.repo
    fi
  fi
}

fixpercona_epel() {
  # prevent percona-xtrabackup install via epel yum repo
  if [[ -f /etc/yum.repos.d/epel.repo && "$(grep '^exclude=' /etc/yum.repos.d/epel.repo | grep percona-xtrabackup > /dev/null 2>&1; echo $?)" = '1' ]]; then
    if [[ "$(grep '^exclude=' /etc/yum.repos.d/epel.repo > /dev/null 2>&1; echo $?)" = '0' ]]; then
    NEW_XTRABACKUPEXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/epel.repo) percona-xtrabackup")
    sed -i "s|^exclude=.*|$NEW_XTRABACKUPEXCLUDES|" /etc/yum.repos.d/epel.repo
    fi
  fi
}

fixnodejs_epel() {
  # prevent node.js 6.x install by epel in favour of nodesource
  # repo via addons/nodejs.sh
  if [[ -f /etc/yum.repos.d/epel.repo && "$(grep '^exclude=' /etc/yum.repos.d/epel.repo | grep nodejs > /dev/null 2>&1; echo $?)" = '1' ]]; then
    if [[ "$(grep '^exclude=' /etc/yum.repos.d/epel.repo > /dev/null 2>&1; echo $?)" = '0' ]]; then
    NEW_NODEJSEXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/epel.repo) nodejs")
    sed -i "s|^exclude=.*|$NEW_NODEJSEXCLUDES|" /etc/yum.repos.d/epel.repo
    fi
  fi
}

fixnginx_epel() {
  # prevent nginx install via epel yum repo
  if [[ -f /etc/yum.repos.d/epel.repo && "$(grep '^exclude=' /etc/yum.repos.d/epel.repo | grep nginx > /dev/null 2>&1; echo $?)" = '1' ]]; then
    if [[ "$(grep '^exclude=' /etc/yum.repos.d/epel.repo > /dev/null 2>&1; echo $?)" = '0' ]]; then
    NEW_NGINXEXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/epel.repo) nginx")
    sed -i "s|^exclude=.*|$NEW_NGINXEXCLUDES|" /etc/yum.repos.d/epel.repo
    fi
  fi
}

fixsclutils_epel() {
  # prevent scl-utils install via epel yum repo
  if [[ -f /etc/yum.repos.d/epel.repo && "$(grep '^exclude=' /etc/yum.repos.d/epel.repo | grep scl-utils > /dev/null 2>&1; echo $?)" = '1' ]]; then
    if [[ "$(grep '^exclude=' /etc/yum.repos.d/epel.repo > /dev/null 2>&1; echo $?)" = '0' ]]; then
    NEW_SCLUTILSEXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/epel.repo) scl-utils")
    sed -i "s|^exclude=.*|$NEW_SCLUTILSEXCLUDES|" /etc/yum.repos.d/epel.repo
    fi
  fi
}

fixclamav_epel() {
  # prevent clamav-devel install by epel in favour of rpmforge version
  # https://community.centminmod.com/posts/38359/
  if [[ -f /etc/yum.repos.d/epel.repo && "$(grep '^exclude=' /etc/yum.repos.d/epel.repo | grep 'clamav-devel' > /dev/null 2>&1; echo $?)" = '1' ]]; then
    if [[ "$(grep '^exclude=' /etc/yum.repos.d/epel.repo > /dev/null 2>&1; echo $?)" = '0' ]]; then
    NEW_CLAMAVDEVELEXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/epel.repo) clamav-devel")
    sed -i "s|^exclude=.*|$NEW_CLAMAVDEVELEXCLUDES|" /etc/yum.repos.d/epel.repo
    fi
  fi
  # prevent mongodb epel install in favour of official repo install
  # https://docs.mongodb.com/manual/tutorial/install-mongodb-on-red-hat/
  if [[ -f /etc/yum.repos.d/epel.repo && "$(grep '^exclude=' /etc/yum.repos.d/epel.repo | grep 'mongodb\*' > /dev/null 2>&1; echo $?)" = '1' ]]; then
    if [[ "$(grep '^exclude=' /etc/yum.repos.d/epel.repo > /dev/null 2>&1; echo $?)" = '0' ]]; then
    NEW_MONGODBEXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/epel.repo) mongodb*")
    sed -i "s|^exclude=.*|$NEW_MONGODBEXCLUDES|" /etc/yum.repos.d/epel.repo
    fi
  fi
}

c7mariadb_tmpdir() {
  # fix for mariadb 10.1.16 introduced ProtecHome=true setting
  # https://jira.mariadb.org/browse/MDEV-10399
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ ! -f /etc/systemd/system/mariadb.service.d/protecthome.conf && -d /etc/systemd/system/mariadb.service.d/ ]]; then
    echo "Update MariaDB 10 setting for ProtectHome=false"
cat > "/etc/systemd/system/mariadb.service.d/protecthome.conf" <<TDF
[Service]
ProtectSystem=false
ProtectHome=false
TDF
  systemctl daemon-reload
  cmservice_if_enabled mariadb restart
 elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ -f /etc/systemd/system/mariadb.service.d/protecthome.conf && -z "$(grep 'ProtectSystem=false' /etc/systemd/system/mariadb.service.d/protecthome.conf)" ]]; then
    # fix https://community.centminmod.com/posts/54571/ CentOS 7.4 changes
    echo "Update MariaDB 10 setting for ProtectSystem=false addition"
cat > "/etc/systemd/system/mariadb.service.d/protecthome.conf" <<TDF
[Service]
ProtectSystem=false
ProtectHome=false
TDF
  systemctl daemon-reload
  cmservice_if_enabled mariadb restart
  fi
}

mariadb_openfilesfix() {
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ ! -f /etc/systemd/system/mariadb.service.d/openfileslimit.conf && -d /etc/systemd/system/mariadb.service.d/ ]]; then
    echo "Update MariaDB 10 setting for LimitNOFILE=524288"
cat > "/etc/systemd/system/mariadb.service.d/openfileslimit.conf" <<TDG
[Service]
LimitNOFILE=524288
TDG
  systemctl daemon-reload
  cmservice_if_enabled mariadb restart
  fi
}

mariadb_oomfix() {
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [[ ! -f /etc/systemd/system/mariadb.service.d/oomscoreadjust.conf && -d /etc/systemd/system/mariadb.service.d/ ]]; then
    echo "Update MariaDB 10 setting for OOMScoreAdjust=-1000"
cat > "/etc/systemd/system/mariadb.service.d/oomscoreadjust.conf" <<TDG
[Service]
OOMScoreAdjust=-1000
TDG
  systemctl daemon-reload
  cmservice_if_enabled mariadb restart
  fi
}

fixlibmysqlclient_symlink() {
  if [ "$(uname -m)" == 'x86_64' ]; then
    FIXMDB_LIBDIR='lib64'
  else
    FIXMDB_LIBDIR='lib'
  fi
  if [[ ! -f "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so" ]] && [[ -f "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so.20" ]]; then
    mkdir -p "/usr/${FIXMDB_LIBDIR}/mysql"
    rm -rf "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
    ln -s "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so.20" "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
    # ls -lah "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
  elif [[ ! -f "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so" ]] && [[ -f "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so.18" ]]; then
    mkdir -p "/usr/${FIXMDB_LIBDIR}/mysql"
    rm -rf "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
    ln -s "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so.18" "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
    # ls -lah "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
  elif [[ ! -f "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so" ]] && [[ -f "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so.16" ]]; then
    mkdir -p "/usr/${FIXMDB_LIBDIR}/mysql"
    rm -rf "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
    ln -s "/usr/${FIXMDB_LIBDIR}/libmysqlclient.so.16" "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
    # ls -lah "/usr/${FIXMDB_LIBDIR}/mysql/libmysqlclient.so"
  fi
}

fixphpfpm_includes() {
  # in line with https://www.nginx.com/resources/wiki/start/topics/examples/phpfcgi/
  if [ -d /usr/local/nginx/conf ]; then
  {
  DT=$(date +"%d%m%y-%H%M%S")
  for pifinc in $(find /usr/local/nginx/conf -type f -name "*.conf" | grep php); do
    if [[ "$(grep 'shave 200+ ms' $pifinc)" && "$(grep 'try_files' $pifinc)" ]]; then
      echo "updating php-fpm config files syntax"
      echo $pifinc
      sed -i 's|location ~ \\.php$ {|location ~ [^\/]\\.php(\/\|$) {|' $pifinc
      sed -i 's|fastcgi_split_path_info ^(.+\\.php)(/.+)$;|fastcgi_split_path_info ^(.+\?\\.php)(/.*)$;|' $pifinc
      sed -i 's|    *fastcgi_param  SCRIPT_FILENAME    $request_filename;|    #fastcgi_param  SCRIPT_FILENAME    $request_filename;|' $pifinc
      sed -i 's|    *#fastcgi_param  SCRIPT_FILENAME  $document_root$fastcgi_script_name;|    fastcgi_param  SCRIPT_FILENAME  $document_root$fastcgi_script_name;|' $pifinc
      sed -i 's|try_files $uri =404;|if (!-f $document_root$fastcgi_script_name) { return 404; }|' $pifinc
      grep -E 'location|fastcgi_split_path_info|fastcgi_param  SCRIPT_FILENAME|404' $pifinc
      echo "y" > /tmp/phpinc-restart-check
    fi
  done
    if [ -f /tmp/phpinc-restart-check ]; then
      rm -rf /tmp/phpinc-restart-check
      cmservice_if_enabled nginx restart
      cmservice_if_enabled php-fpm restart
    fi
  } 2>&1 | tee "/root/centminlogs/fixphpfpm_includes_${DT}.log"
  # remove log if empty
  if [ ! -s "/root/centminlogs/fixphpfpm_includes_${DT}.log" ]; then
    rm -rf "/root/centminlogs/fixphpfpm_includes_${DT}.log"
  fi
  fi
}

fixphpfpm_httpproxy() {
  # CVE-2016-5385
  # https://www.nginx.com/blog/mitigating-the-httpoxy-vulnerability-with-nginx/
  # without nginx.conf a restart would only stop a running nginx
  if [ -f /usr/local/nginx/conf/nginx.conf ]; then
  {
  DT=$(date +"%d%m%y-%H%M%S")
  for pif in $(find /usr/local/nginx/conf -type f -name "*.conf" -o -name "fastcgi_params" | grep -E 'php|fastcgi_params'); do
    if [[ "$(grep 'fastcgi_param  HTTPS' $pif)" && ! "$(grep 'HTTP_PROXY' $pif)" ]]; then
      echo "updating php-fpm config files to block Proxy header / HTTP_PROXY"
      echo $pif
      #sed -i '/HTTP_PROXY/d' $pif
      #sed -e 's|fastcgi_param  HTTPS              $https if_not_empty;|fastcgi_param  HTTPS              $https if_not_empty;\nfastcgi_param  HTTP_PROXY         "";|' $pif | grep HTTP_PROXY
      sed -i 's|fastcgi_param  HTTPS              $https if_not_empty;|fastcgi_param  HTTPS              $https if_not_empty;\nfastcgi_param  HTTP_PROXY         "";|' $pif
      grep 'HTTP_PROXY' $pif
      echo "y" > /tmp/phprestart-check
    fi
  done
    if [ -f /tmp/phprestart-check ]; then
      rm -rf /tmp/phprestart-check
      cmservice_if_enabled nginx restart
      cmservice_if_enabled php-fpm restart
    fi
  } 2>&1 | tee "/root/centminlogs/fixphpfpm_httpproxy_${DT}.log"
  # remove log if empty
  if [ ! -s "/root/centminlogs/fixphpfpm_httpproxy_${DT}.log" ]; then
    rm -rf "/root/centminlogs/fixphpfpm_httpproxy_${DT}.log"
  fi
  fi
}

nginx_mutexoff() {
  # http://hg.nginx.org/nginx/rev/d82b3c344e7e
  if [[ -f /usr/local/nginx/conf/nginx.conf && "$(grep -q 'accept_mutex on' /usr/local/nginx/conf/nginx.conf)" ]]; then
    sed -i 's|accept_mutex .*|accept_mutex off;|' /usr/local/nginx/conf/nginx.conf
  fi
}

check_jemstatsfile() {
  # skip for el9
  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' ]] && [[ ! -f /usr/bin/jemalloc-stats && -f /usr/bin/jemalloc.sh ]]; then
    jemalloc_printstats
  fi
}

gitenv_askupdate() {
  DT=$(date +"%d%m%y-%H%M%S")
  {
    if [[ -d "${SCRIPT_DIR}/.git" ]]; then
      # if git remote repo url is not same as one defined in giturl.txt then pull a new copy of
      # centmin mod code locally using giturl.txt defined git repo name
      GET_GITVER=$(git --version | awk '{print $3}' | sed -e 's|\.||g' | cut -c1,2)
      # https://github.com/centminmod/centminmod/raw/${branchname}/giturl.txt
      # check if you can properly resolve raw.githubusercontent.com first in case of dns outpages
      # issues at github end https://community.centminmod.com/threads/centmin-mod-github-com-repo-504-timeouts.9232/
      CURL_GITURLCHECKER=$(curl -s${ipv_forceopt} https://raw.githubusercontent.com/centminmod/centminmod/${branchname}/giturl.txt >/dev/null 2>&1; echo $?)
      if [[ "$CURL_GITURLCHECKER" = '0' ]]; then
        CURL_GITURL=$(curl -s${ipv_forceopt} https://raw.githubusercontent.com/centminmod/centminmod/${branchname}/giturl.txt)
      else
        # just default to https://github.com/centminmod/centminmod.git if can not resolve the
        # https://raw.githubusercontent.com/centminmod/centminmod/${branchname}/giturl.txt
        # url link
        CURL_GITURL='https://github.com/centminmod/centminmod.git'
      fi
      # only a https github.com/gitlab.com git url, else the default repo
      [[ "$CURL_GITURL" =~ ^https://(github|gitlab)\.com/[A-Za-z0-9._/-]+\.git$ ]] || CURL_GITURL='https://github.com/centminmod/centminmod.git'
      # if git version >1.8 use supported ls-remote --get-url flag otherwise use alternative
      if [[ "$GET_GITVER" -ge '18' ]]; then
        GET_GITREMOTEURL=$(cd /usr/local/src/centminmod >/dev/null 2>&1; git ls-remote --get-url)
      else
        GET_GITREMOTEURL=$(cd /usr/local/src/centminmod >/dev/null 2>&1; git remote -v | awk '/\(fetch/ {print $2}' | head -n1)
      fi
      if [[ "$GET_GITREMOTEURL" != "$CURL_GITURL" ]] && [[ ! -z "$CURL_GITURL" ]]; then
        cecho "-------------------------------------------------------------" $boldgreen
        cecho " Centmin Mod remote branch has changed" $boldyellow
        cecho " from $GET_GITREMOTEURL" $boldyellow
        cecho " to $CURL_GITURL" $boldyellow
        cecho "-------------------------------------------------------------" $boldgreen
        read -ep " Do you want to update the Centmin Mod Git repo url ? [y/n]: " updategitrepourl
        if [[ "$updategitrepourl" = [yY] ]]; then
          gitenv_setup
          cecho "-------------------------------------------------------------" $boldgreen
        fi
    fi
      pushd "${SCRIPT_DIR}" >/dev/null 2>&1
      git fetch >/dev/null 2>&1
      gitfetch_rc=$?
      popd >/dev/null 2>&1
    if [[ "$(cd /usr/local/src/centminmod >/dev/null 2>&1; git rev-parse HEAD)" != "$(cd /usr/local/src/centminmod >/dev/null 2>&1; git rev-parse @{u})" ]]; then
        # if remote branch commits don't match local commit, then there are new updates need
        # pulling
        cecho "-------------------------------------------------------------" $boldgreen
        cecho " Centmin Mod code updates available for /usr/local/src/centminmod" $boldyellow
        cecho " List of updates: community.centminmod.com/forums/41/?prefix_id=19" $boldyellow
        cecho "-------------------------------------------------------------" $boldgreen
        read -ep " Do you want to update your local Centmin Mod Git code ? [y/n]: " updategitcode
        if [[ "$updategitcode" = [yY] ]]; then
          gitenv_update
          cecho "-------------------------------------------------------------" $boldgreen
        fi
      elif [[ "$gitfetch_rc" -ne '0' ]]; then
        cecho "-------------------------------------------------------------" $boldgreen
        cecho " git fetch failed, can't check for Centmin Mod updates" $boldyellow
        cecho " check: cd ${SCRIPT_DIR} && git fetch" $boldyellow
        cecho "-------------------------------------------------------------" $boldgreen
      else
        # no new commits/updates available
        cecho "-------------------------------------------------------------" $boldgreen
        cecho " Centmin Mod local code is up to date at /usr/local/src/centminmod" $boldyellow
        cecho " no available updates at this time..." $boldyellow
        cecho "-------------------------------------------------------------" $boldgreen
      fi
    fi
  } 2>&1 | tee /root/centminlogs/centminmod_${SCRIPT_VERSION}_${DT}_git_updatecur_branch.log
}

wgetver_check() {
  if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
    WGET_VERSION=$WGET_VERSION_SEVEN
    WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
    WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"
  fi
  if [[ "$CENTOS_EIGHT" -eq '8' ]]; then
    WGET_VERSION=$WGET_VERSION_EIGHT
    WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
    WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"
  fi
  if [[ "$CENTOS_NINE" -eq '9' ]]; then
    WGET_VERSION=$WGET_VERSION_NINE
    WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
    WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"
  fi
  if [[ "$CENTOS_TEN" -eq '10' ]]; then
    WGET_VERSION=$WGET_VERSION_TEN
    WGET_FILENAME="wget-${WGET_VERSION}.tar.gz"
    WGET_LINK="${LOCALCENTMINMOD_MIRROR}/centminmodparts/wget/${WGET_FILENAME}"
  fi
  # only check if on 64bit OS
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    if [[ "$(wget -V | head -n1 | awk '{print $3}' | grep -q ${WGET_VERSION} >/dev/null 2>&1; echo $?)" != '0' ]] || [[ "$(pcre-config --version | grep -q ${PCRE_VERSION} >/dev/null 2>&1; echo $?)" != '0' ]]; then
      if [[ "$LOWMEM_INSTALL" != [yY] ]]; then
        if [[ -f "${SCRIPT_DIR}/addons/wget.sh" && -f /usr/local/sbin/nginx ]]; then
          echo "update wget ${WGET_VERSION} & pcre ${PCRE_VERSION} version... one time task"
          sleep 6
          "${SCRIPT_DIR}/addons/wget.sh" install
        fi
      fi
    elif [[ -f "${SCRIPT_DIR}/addons/wget.sh" && -f /usr/local/bin/pcretest && "$(/usr/local/bin/pcretest -C | grep 'No UTF-8 support' >/dev/null 2>&1; echo $?)" = '0' ]]; then
      echo "fix pcre install for missing UTF8 support... one time task"
      sleep 6
      "${SCRIPT_DIR}/addons/wget.sh" pcre
    elif [[ -f "${SCRIPT_DIR}/addons/wget.sh" && -f /usr/local/bin/pcretest && "$(/usr/local/bin/pcretest -C | grep 'No just-in-time compiler support' >/dev/null 2>&1; echo $?)" = '0' ]]; then
      echo "add pcre jit support... one time task"
      sleep 6
      "${SCRIPT_DIR}/addons/wget.sh" pcre
    fi
    if [[ "$(uname -m)" != 'x86_64' ]]; then
      if [ -f /root/.wgetrc ]; then
        \cp -fp /root/.wgetrc /root/.wgetrc-bak
        echo "ca_certificate=/etc/pki/tls/certs/ca-bundle.crt" > /root/.wgetrc
      else
        echo "ca_certificate=/etc/pki/tls/certs/ca-bundle.crt" > /root/.wgetrc
      fi
    fi
  fi
}

axelcheck() {
  if [[ -f /usr/local/bin/axel || -f /usr/bin/axel ]]; then
    if [[ "$(axel -V | awk '/version/ {print $3}')" != "${AXEL_VER}" ]] || [[ -f /usr/local/bin/axel && ! -d "${DIR_TMP}/axel-${AXEL_VER}" && ! -f "${DIR_TMP}/${AXEL_LINKFILE}" ]]; then
      echo "update axel version... one time task"
      sleep 3
      install_axel silent
    fi
  fi
}

set_logdate() {
  DT=$(date +"%d%m%y-%H%M%S")
}

# Convert nginx version to integer for comparison (1.29.1 -> 1029001)
nginx_version_to_int() {
    local version=$1
    echo "$version" | awk -F. '{print $1 * 1000000 + $2 * 1000 + $3}'
}

# Convert redis version to integer for comparison (7.2.11 -> 7002011)
redis_version_to_int() {
    local version=$1
    echo "$version" | awk -F. '{print $1 * 1000000 + $2 * 1000 + $3}'
}

ngxver_checker() {
  if [[ "$(which nginx >/dev/null 2>&1; echo $?)" = '0' ]]; then
    LATEST_NGINXVERS=$(curl -${ipv_forceopt}sL --connect-timeout 10 https://nginx.org/download/ 2>&1 | grep -Eo 'nginx-[0-9]+\.[0-9]+\.[0-9]+\.tar\.gz' | sed -E 's/^nginx-([0-9]+\.[0-9]+\.[0-9]+)\.tar\.gz$/\1/' | sort -V | tail -n1 2>&1)
    CURRENT_NGINXVERS=$(nginx -v 2>&1 | awk -F '/' '{print $2}')
    
    # Convert versions to integers for proper comparison
    CURRENT_NGINXVERS_INT=$(nginx_version_to_int "$CURRENT_NGINXVERS")
    LATEST_NGINXVERS_INT=$(nginx_version_to_int "$LATEST_NGINXVERS")
    
    # Only show update notification if latest is genuinely newer
    if [[ $LATEST_NGINXVERS_INT -gt $CURRENT_NGINXVERS_INT ]]; then
      echo
      cecho "-------------------------------------------------------------" $boldgreen
      echo "* Current Nginx Version: $CURRENT_NGINXVERS"
      echo "* Latest Nginx Available: $LATEST_NGINXVERS (centminmod.com/nginxnews)"
      cecho "-------------------------------------------------------------" $boldgreen
      echo
    fi
  fi
}

yum_updates_held() {
  # packages in the yum list updates output file $1 that are missing from the
  # yum check-update output $2, run with the options of the yum update the
  # notice prints: version locked. dnf list ignores version locks even with
  # the versionlock plugin enabled; check-update and update apply them.
  awk '
    FILENAME == ARGV[1] && /^Obsoleting Packages/ {obsoletes = 1}
    FILENAME == ARGV[1] && obsoletes {next}
    $1 !~ /\.(noarch|x86_64|i686)$/ {next}
    {name = $1; sub(/\.[^.]+$/, "", name)}
    FILENAME == ARGV[1] {free[name] = 1; next}
    !(name in free) && !seen[name]++ {printf "%s%s", sep, name; sep = " "}
  ' <(printf '%s\n' "$2") "$1"
}

yumupdatechecker() {
  if [[ "$INITIALINSTALL" != [yY] ]]; then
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

    if [ -f /etc/yum/pluginconf.d/versionlock.conf ]; then
        VERSIONLOCK_REPO=',versionlock'
    else
        VERSIONLOCK_REPO=""
    fi
    if [[ -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/city-fan.org.repo ]] && [[ -f /usr/bin/php56 || -f /usr/bin/php70 || -f /usr/bin/php71 || -f /usr/bin/php72 || -f /usr/bin/php73 ]]; then
      YENABLEREPOS='remi,city-fan.org,remi-test'
      YEXCLUDE='nginx* mysql*'
    elif [[ -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/city-fan.org.repo ]]; then
      YENABLEREPOS='remi,city-fan.org'
      YEXCLUDE='nginx* php* mysql*'
    elif [ -f /etc/yum.repos.d/remi.repo ]; then
      YENABLEREPOS='remi'
      YEXCLUDE='nginx* php* mysql*'
    else
      YENABLEREPOS=""
      YEXCLUDE='nginx* php* mysql*'
    fi
    YYUM_PARAMETER="--disableplugin=priorities${VERSIONLOCK_REPO} --setopt=deltarpm=0"
    YYUM_UPDATEPARAMETER="--disableplugin=priorities --setopt=deltarpm=0"
    # if IUS Community python34u, python35u or python36u packages installed from addons installers
    # ensure that system/EPEL versions of python34 and python36 are excluded from yum list & yum updates
    if [[ "$(yum list installed python34u* python35u* python36u* -q --exclude=python* > /dev/null 2>&1 ; echo $?)" -eq '0' ]]; then
      PROMPT_FOR_BASE_PYTHON='y'
      YUM_EXCLUDE_PYTHON=' --exclude=python34-*,python35-*,python36-*'
    else
      YUM_EXCLUDE_PYTHON=""
    fi
    echo
    echo " checking for YUM updates... please wait..."
    # only check if last yum update was over 24hrs ago
    LASTYUMCHECK_EPOCHDATE=$(date -d "$(awk '/Updated: / {print $1,$2,$3}' "$YUMLOG_FILE" | tail -1)" +%s)
    # LASTYUMHISTORYCHECK_EPOCHDATE=$(date -d $(history | grep 'yum' | grep update | grep -v list | tail -1 | awk '{print $2}' | sed -e 's|\[||g' -e 's|\]||g' -e 's|\.|\/|g') +%s)
    TODAY_EPOCHDATE=$(date +%s)
    SEC_SINCELASTUPDATE=$(echo ${TODAY_EPOCHDATE} - ${LASTYUMCHECK_EPOCHDATE} | bc)
    # SEC_SINCEHISTORYLASTUPDATE=$(echo ${TODAY_EPOCHDATE} - ${LASTYUMHISTORYCHECK_EPOCHDATE} | bc)
    if [[ -f /etc/yum.repos.d/remi.repo || -f /etc/yum.repos.d/city-fan.org.repo ]]; then
      if [[ "$MENUEXIT_ALWAYS_YUMCHECK" = [yY] ]]; then
        UPDATE_CHECK=$(/usr/bin/yum $YYUM_PARAMETER -e 0 -d 0 check-update --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} --exclude="$YEXCLUDE" 1> /dev/null 2>&1; echo $?)
      elif [[ "$MENUEXIT_ALWAYS_YUMCHECK" != [yY] && "${SEC_SINCELASTUPDATE}" -gt '86400' ]]; then
        UPDATE_CHECK=$(/usr/bin/yum $YYUM_PARAMETER -e 0 -d 0 check-update --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} --exclude="$YEXCLUDE" 1> /dev/null 2>&1; echo $?)
      else
        UPDATE_CHECK=1
      fi
    else
      if [[ "$MENUEXIT_ALWAYS_YUMCHECK" = [yY] ]]; then
        UPDATE_CHECK=$(/usr/bin/yum $YYUM_PARAMETER -e 0 -d 0 check-update --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} --exclude="$YEXCLUDE" 1> /dev/null 2>&1; echo $?)
      elif [[ "$MENUEXIT_ALWAYS_YUMCHECK" != [yY] && "${SEC_SINCELASTUPDATE}" -gt '86400' ]]; then
        UPDATE_CHECK=$(/usr/bin/yum $YYUM_PARAMETER -e 0 -d 0 check-update --exclude="$YEXCLUDE" 1> /dev/null 2>&1; echo $?)
      else
        UPDATE_CHECK=1
      fi
    fi
    if [[ "$UPDATE_CHECK" = '100' ]]; then
      echo
      if [[ "$(hostname -f 2>&1 | grep -w 'Unknown host')" || "$(hostname -f 2>&1 | grep -w 'service not known')" ]]; then
        SERVERHOSTNAME=$(hostname)
      else
        SERVERHOSTNAME=$(hostname -f)
      fi
      cecho "-------------------------------------------------------------" $boldgreen
      cecho "  New YUM Updates available for host $SERVERHOSTNAME" $boldyellow
      cecho "-------------------------------------------------------------" $boldgreen
      cecho "  To list available YUM Updates type: " $boldyellow
      cecho "-------------------------------------------------------------" $boldgreen
      if [[ -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/city-fan.org.repo ]] && [[ -f /usr/bin/php56 || -f /usr/bin/php70 || -f /usr/bin/php71 || -f /usr/bin/php72 || -f /usr/bin/php73 ]]; then
        echo "  yum list updates $YYUM_PARAMETER --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} --disableexcludes=main,remi"
      elif [[ -f /etc/yum.repos.d/remi.repo || -f /etc/yum.repos.d/city-fan.org.repo ]]; then
        echo "  yum list updates $YYUM_PARAMETER --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON}"
      else
        echo "  yum list updates $YYUM_PARAMETER"
      fi
      if [[ -f /usr/local/bin/kernel-update && "$(uname -r | grep -o elrepo)" = 'elrepo' ]]; then
        echo
        cecho "-------------------------------------------------------------" $boldgreen
        cecho "  To Check For ELRepo Kernel Updates type: " $boldyellow
        cecho "-------------------------------------------------------------" $boldgreen
        echo "/usr/local/bin/kernel-update"
        echo
      fi
      cecho "-------------------------------------------------------------" $boldgreen
      cecho "  Following Updates are available: " $boldyellow
      cecho "-------------------------------------------------------------" $boldgreen
      if [[ "$CENTOS_NINE" = '9' ]]; then
        REMI_IMAGEMAGICK_PKGNAME=''
      elif [[ "$CENTOS_EIGHT" = '8' ]]; then
        REMI_IMAGEMAGICK_PKGNAME=''
      elif [[ "$CENTOS_SEVEN" = '7' ]]; then
        REMI_IMAGEMAGICK_PKGNAME='6'
      elif [[ "$CENTOS_SIX" = '6' ]]; then
        REMI_IMAGEMAGICK_PKGNAME='6'
      else
        REMI_IMAGEMAGICK_PKGNAME="6"
      fi
      if [[ "$CENTOS_NINE" -eq '9' ]] && [[ -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/city-fan.org.repo ]] && [[ -f /usr/bin/php56 || -f /usr/bin/php70 || -f /usr/bin/php71 || -f /usr/bin/php72 || -f /usr/bin/php73 || -f /usr/bin/php74 || -f /usr/bin/php80 || -f /usr/bin/php81 || -f /usr/bin/php82 ]]; then
        yum -q list updates $YYUM_PARAMETER --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} --disableexcludes=main,remi | grep -v 'Updated Packages' | tee "/root/centminlogs/yumcheck-imagemagick-$DT.txt"
        IMAGEMAGICK_UPDATECHECK=$(grep "ImageMagick${REMI_IMAGEMAGICK_PKGNAME}" "/root/centminlogs/yumcheck-imagemagick-$DT.txt" >/dev/null 2>&1; echo $?)
      elif [[ "$CENTOS_EIGHT" -eq '8' ]] && [[ -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/city-fan.org.repo ]] && [[ -f /usr/bin/php56 || -f /usr/bin/php70 || -f /usr/bin/php71 || -f /usr/bin/php72 || -f /usr/bin/php73 || -f /usr/bin/php74 || -f /usr/bin/php80 || -f /usr/bin/php81 || -f /usr/bin/php82 ]]; then
        yum -q list updates $YYUM_PARAMETER --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} --disableexcludes=main,remi | grep -v 'Updated Packages' | tee "/root/centminlogs/yumcheck-imagemagick-$DT.txt"
        IMAGEMAGICK_UPDATECHECK=$(grep "ImageMagick${REMI_IMAGEMAGICK_PKGNAME}" "/root/centminlogs/yumcheck-imagemagick-$DT.txt" >/dev/null 2>&1; echo $?)
      elif [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/city-fan.org.repo ]] && [[ -f /usr/bin/php56 || -f /usr/bin/php70 || -f /usr/bin/php71 || -f /usr/bin/php72 || -f /usr/bin/php73 || -f /usr/bin/php74 || -f /usr/bin/php80 || -f /usr/bin/php81 || -f /usr/bin/php82 ]]; then
        yum -q list updates $YYUM_PARAMETER --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} --disableexcludes=main,remi | grep -v 'Updated Packages' | tee "/root/centminlogs/yumcheck-imagemagick-$DT.txt"
        IMAGEMAGICK_UPDATECHECK=$(grep "ImageMagick${REMI_IMAGEMAGICK_PKGNAME}" "/root/centminlogs/yumcheck-imagemagick-$DT.txt" >/dev/null 2>&1; echo $?)
      elif [[ -f /etc/yum.repos.d/remi.repo || -f /etc/yum.repos.d/city-fan.org.repo ]]; then
        yum -q list updates $YYUM_PARAMETER --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} | grep -v 'Updated Packages' | tee "/root/centminlogs/yumcheck-imagemagick-$DT.txt"
        IMAGEMAGICK_UPDATECHECK=$(grep "ImageMagick${REMI_IMAGEMAGICK_PKGNAME}" "/root/centminlogs/yumcheck-imagemagick-$DT.txt" >/dev/null 2>&1; echo $?)
      else
        yum -q list updates $YYUM_PARAMETER | grep -v 'Updated Packages' | tee "/root/centminlogs/yumcheck-imagemagick-$DT.txt"
        IMAGEMAGICK_UPDATECHECK=$(grep "ImageMagick${REMI_IMAGEMAGICK_PKGNAME}" "/root/centminlogs/yumcheck-imagemagick-$DT.txt" >/dev/null 2>&1; echo $?)
      fi
      if [[ "$CENTOS_SEVEN" -eq '7' ]] && [[ -f /etc/yum.repos.d/remi.repo && -f /etc/yum.repos.d/city-fan.org.repo ]] && [[ -f /usr/bin/php56 || -f /usr/bin/php70 || -f /usr/bin/php71 || -f /usr/bin/php72 || -f /usr/bin/php73 || -f /usr/bin/php74 || -f /usr/bin/php80 || -f /usr/bin/php81 || -f /usr/bin/php82 ]]; then
        YUPDATE_ARGS="$YYUM_UPDATEPARAMETER --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON} --disableexcludes=main,remi"
      elif [[ -f /etc/yum.repos.d/remi.repo || -f /etc/yum.repos.d/city-fan.org.repo ]]; then
        YUPDATE_ARGS="$YYUM_UPDATEPARAMETER --enablerepo=${YENABLEREPOS}${YUM_EXCLUDE_PYTHON}"
      else
        YUPDATE_ARGS="$YYUM_UPDATEPARAMETER"
      fi
      # The list above ignores version locks, the yum update printed below
      # keeps them: name the updates it leaves alone apart, with what updates
      # them. check-update exits 100 with updates, 0 without, 1 on failure.
      YUM_FREE=$(yum -q check-update $YUPDATE_ARGS 2>/dev/null)
      YUM_FREE_STATUS=$?
      YUM_HELD=""
      if [[ "$YUM_FREE_STATUS" = '0' || "$YUM_FREE_STATUS" = '100' ]]; then
        YUM_HELD=$(yum_updates_held "/root/centminlogs/yumcheck-imagemagick-$DT.txt" "$YUM_FREE")
      fi
      rm -rf "/root/centminlogs/yumcheck-imagemagick-$DT.txt"
      echo
      cecho "-------------------------------------------------------------" $boldgreen
      cecho "  To update type these commands: " $boldyellow
      cecho "-------------------------------------------------------------" $boldgreen
      if [[ -n "$YUM_HELD" ]]; then
        if ! YUM_HELD_NOTICE=$(bash "${SCRIPT_DIR}/tools/php-libs-versionlock.sh" notice $YUM_HELD 2>/dev/null) || [[ -z "$YUM_HELD_NOTICE" ]]; then
          YUM_HELD_NOTICE="  version locked, yum update leaves them alone:"$'\n'"    $YUM_HELD"
        fi
        echo "$YUM_HELD_NOTICE"
        echo
      fi
      if [ "$IMAGEMAGICK_UPDATECHECK" -eq '0' ]; then
        if [[ "$YUM_FREE_STATUS" = '0' ]]; then
          echo "  run centmin.sh menu option 15 to update imagick PHP ext"
        else
          echo "  run centmin.sh menu option 15 to update imagick PHP ext then run: "
        fi
        echo
      fi
      if [[ "$YUM_FREE_STATUS" = '0' ]]; then
        echo "  yum update has nothing to install: it leaves every update listed above alone"
      else
        echo "  yum update $YUPDATE_ARGS"
      fi
      echo
      if [[ "$CENTOS_SEVEN" = '7' && "$PROMPT_FOR_BASE_PYTHON" = [yY] ]]; then
        echo "detected python36u IUS Community YUM packages installed"
        echo "For CentOS 7 they have been replaced with native CentOS 7.7+"
        echo "python3 packages now"
        echo
        echo "One time task to run the addons/python36_install.sh script"
        echo "to switch from python36u to python3 packages for Python 3.6"
        echo "before doing YUM update command, run the script at:"
        echo "/usr/local/src/centminmod/addons/python36_install.sh"
      fi
      echo
    else
      echo " no YUM updates available"
    fi
  fi
}

setupemailcheck() {
  if [[ "$INITIALINSTALL" != [yY] ]]; then
    if [ -f /etc/centminmod/email-primary.ini ]; then
      if [ ! -s /etc/centminmod/email-primary.ini ]; then
        PEMAIL_NOSET='y'
      fi
    else
      PEMAIL_NOSET='y'
    fi
    if [ -f /etc/centminmod/email-secondary.ini ]; then
      if [ ! -s /etc/centminmod/email-secondary.ini ]; then
        SEMAIL_NOSET='y'
      fi
    else
      SEMAIL_NOSET='y'
    fi
    if [[ "$PEMAIL_NOSET" = 'y' || "$SEMAIL_NOSET" = 'y' ]] && [[ "$INITIALINSTALL" != [yY] ]]; then
      if [ -f "${SCRIPT_DIR}/tools/email.sh" ]; then
        "${SCRIPT_DIR}/tools/email.sh"
      fi
    fi
  fi
}

selinxcheck() {
  # check if selinux is disabled, if not abort and prompt to reboot

  if [ ! -f /usr/sbin/sestatus ]; then
    yum -q -y install policycoreutils
  fi

  if [ ! -f /usr/sbin/setenforce ]; then
    yum -q -y install libselinux-utils
  fi  

  if [[ -z "$(sestatus | grep disabled)" && -f /etc/selinux/config ]]; then
    echo "---------------------------------------------------------------"
    echo "SELINUX linux detected"
    echo "---------------------------------------------------------------"
    echo "disabling SELINUX..."
    echo "will require a server reboot before running initial install"
    # sleep 3
    sed -i 's/SELINUX=enforcing/SELINUX=disabled/g' /etc/selinux/config && setenforce 0
    sed -i 's/SELINUX=permissive/SELINUX=disabled/g' /etc/selinux/config && setenforce 0
    echo
    echo "SELINUX disabled, please reboot server and rerun install"
    echo "on reboot you can find the centmin.sh file located at:"
    echo "echo $(pwd)"
    echo "---------------------------------------------------------------"
    # exit 0
  elif [[ -z "$(sestatus | grep disabled)" && -f /etc/sysconfig/selinux ]]; then
    echo "---------------------------------------------------------------"
    echo "SELINUX linux detected"
    echo "---------------------------------------------------------------"
    echo "disabling SELINUX..."
    echo "will require a server reboot before running initial install"
    # sleep 3
    sed -i 's/SELINUX=enforcing/SELINUX=disabled/g' /etc/sysconfig/selinux && setenforce 0
    sed -i 's/SELINUX=permissive/SELINUX=disabled/g' /etc/sysconfig/selinux && setenforce 0
    echo
    echo "SELINUX disabled, please reboot server and rerun install"
    echo "on reboot you can find the centmin.sh file located at:"
    echo "echo $(pwd)"
    echo "---------------------------------------------------------------"
    # exit 0 
  fi
}

reuseportchecks() {
  if [[ "$INITIALINSTALL" = [yY] ]]; then
    if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
      CHECKREUSEPORT=$(grep --color -Ro SO_REUSEPORT /usr/src/kernels | head -n1 | awk -F ":" '{print $2}')
    fi
    # a kernel that rejects SO_REUSEPORT (ngx_kernel_reuseport returns 3) never gets
    # reuseport: nginx built with it would not start there
    ngx_kernel_reuseport
    ngx_reuseport_rc=$?
    if [[ "$ngx_reuseport_rc" -ne 3 ]] && { [[ "$CHECKREUSEPORT" = 'SO_REUSEPORT' ]] || [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; }; then
      SUPPORT_REUSEPORT=y
      if [ -f /usr/local/nginx/conf/nginx.conf ]; then
        sed -i 's|accept_mutex .*|accept_mutex off;|' /usr/local/nginx/conf/nginx.conf
      fi
    else
      SUPPORT_REUSEPORT=n
      if [ -f /usr/local/nginx/conf/conf.d/virtual.conf ]; then
        sed -i 's| reuseport||' /usr/local/nginx/conf/conf.d/virtual.conf
      fi
    fi
  fi
}

rclocalchecks() {
  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [ ! "$(grep '/var/run/php-fpm' /etc/rc.local)" ]; then
    echo 'if [ ! -d /var/run/php-fpm/ ]; then mkdir -p /var/run/php-fpm/; fi' >> /etc/rc.local
  fi

# https://community.centminmod.com/posts/52406/
if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] && [ ! -f /etc/rc.d/rc.local ]; then


if [[ "$CENTOS_SEVEN" = '7' ]]; then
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
fi

if [[ "$CENTOS_EIGHT" = '8' ]]; then
cat > /usr/lib/systemd/system/rc-local.service <<EOF
#  SPDX-License-Identifier: LGPL-2.1+
#
#  This file is part of systemd.
#
#  systemd is free software; you can redistribute it and/or modify it
#  under the terms of the GNU Lesser General Public License as published by
#  the Free Software Foundation; either version 2.1 of the License, or
#  (at your option) any later version.

# This unit gets pulled automatically into multi-user.target by
# systemd-rc-local-generator if /etc/rc.d/rc.local is executable.
[Unit]
Description=/etc/rc.d/rc.local Compatibility
Documentation=man:systemd-rc-local-generator(8)
ConditionFileIsExecutable=/etc/rc.d/rc.local
After=network.target

[Service]
Type=forking
ExecStart=/etc/rc.d/rc.local start
TimeoutSec=0
RemainAfterExit=yes
GuessMainPID=no
EOF
fi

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
  # echo "cat /etc/systemd/system/rc-local.service"
  # cat /etc/systemd/system/rc-local.service
  # echo
  rm -rf /etc/systemd/system/rc-local.service
  rm -rf /var/lock/subsys/local
  systemctl daemon-reload >/dev/null 2>&1
  systemctl stop rc-local.service >/dev/null 2>&1
fi

  chmod +x /etc/rc.d/rc.local
  cd /etc; ln -s rc.d/rc.local /etc/rc.local;
  systemctl daemon-reload >/dev/null 2>&1
  systemctl start rc-local.service >/dev/null 2>&1
  systemctl status rc-local.service --no-pager >/dev/null 2>&1
fi
  if [[ -f /etc/rc.d/rc.local && ! -x /etc/rc.d/rc.local ]]; then
    # centos 7 doesn't give rc.local executable permissions
    # so /etc/rc.local isn't run on reboots like on centos 6
    if [[ "$INITIALINSTALL" = [yY] ]]; then
      ls -lah /etc/rc.d/rc.local
    fi
    chmod +x /etc/rc.d/rc.local
    if [[ "$INITIALINSTALL" = [yY] ]]; then
      ls -lah /etc/rc.d/rc.local
    fi
  fi
}

kernelchecks() {
  if [[ "$(uname -r | cut -d . -f1)" = '4' && "$CHECK_LXD" != [yY] ]]; then
    if [[ "$(cat /proc/sys/net/netfilter/nf_conntrack_helper)" != '0' ]]; then
      echo "linux 4.x kernel related adjustments"
      echo "cat /proc/sys/net/netfilter/nf_conntrack_helper"
      cat /proc/sys/net/netfilter/nf_conntrack_helper
      echo 0 > /proc/sys/net/netfilter/nf_conntrack_helper
      if [[ -z "$(grep 'nf_conntrack_helper' /etc/sysctl.conf)" ]]; then
        echo "net.netfilter.nf_conntrack_helper=0" >> /etc/sysctl.conf
        sysctl -p
      fi
      if [[ -z "$(grep 'nf_conntrack_helper' /etc/rc.local)" ]]; then
        echo "echo 0 > /proc/sys/net/netfilter/nf_conntrack_helper" >> /etc/rc.local
      fi    
      echo "cat /proc/sys/net/netfilter/nf_conntrack_helper"
      cat /proc/sys/net/netfilter/nf_conntrack_helper
    fi  
  fi
}

blockeditorcheck() {
  if [ -f /usr/local/nginx/conf/drop.conf ]; then
  if [[ -z "$(grep 17234 /usr/local/nginx/conf/drop.conf)" ]]; then
    if [ -f "${SCRIPT_DIR}/config/nginx/drop.conf" ]; then
    rm -rf /usr/local/nginx/conf/drop.conf
    \cp -f "${SCRIPT_DIR}/config/nginx/drop.conf" /usr/local/nginx/conf/drop.conf
    fi
  fi
  fi
}

centaltoff() {
  if [[ -f /etc/yum.repos.d/centalt.repo ]]; then
    sed -i 's/enabled=1/enabled=0/g' /etc/yum.repos.d/centalt.repo
    yum clean all -q
  fi
}

forgefix() {
  # remove 404 outdated mirrors
  if [ -f /etc/yum.repos.d/mirrors-rpmforge ]; then
    for l in $(find /etc/yum.repos.d/ -type f -name "mirrors-rpmforge*"); do
      if [[ "$(grep '^http://apt.sw.be' $l >/dev/null 2>&1; echo $?)" = '0' ]]; then
        sed -i '/^http:\/\/apt.sw.be/d' $l;
      fi
    done
  fi
}

axivo_remove() {
  if [ -f /etc/yum.repos.d/axivo.repo ]; then
    # remove Axivo outdated yum repo
    # if detected as being installed
    # yum list installed --disablerepo=* --enablerepo=axivo --disableplugin=priorities | grep axivo
    time $YUMDNFBIN -y -q remove axivo-release >/dev/null 2>&1
    yum clean all -q
  fi
}

csfipsetcheck() {
    if [[ ! -f /proc/user_beancounters ]] && [[ "$(uname -r | grep linode)" || "$(find /lib/modules/`uname -r` -name 'ipset' >/dev/null 2>&1; echo $?)" -eq '0' ]] && [[ "$(virt-what | grep -o lxc)" != 'lxc' ]]; then
        if [[ ! -f /usr/sbin/ipset ]]; then
            # CSF now has ipset support to offload large IP address numbers 
            # from iptables so uses less server resources to handle many IPs
            # does not work with OpenVZ VPS so only implement for non-OpenVZ
            yum -q -y install ipset ipset-devel
            sed -i 's/LF_IPSET = \"0\"/LF_IPSET = \"1\"/' /etc/csf/csf.conf
            setiplimits
        elif [[ -f /usr/sbin/ipset ]]; then
            sed -i 's/LF_IPSET = \"0\"/LF_IPSET = \"1\"/' /etc/csf/csf.conf
            setiplimits
        fi
    elif [[ -f /proc/user_beancounters && "$KERNEL_NUMERICVER" -ge '3000000000' ]] && [[ "$(virt-what | grep -o openvz)" = 'openvz' ]]; then
        # openvz7's 3.10 linux kernels support IPSET
        if [[ ! -f /usr/sbin/ipset ]]; then
            # CSF now has ipset support to offload large IP address numbers 
            # from iptables so uses less server resources to handle many IPs
            # does not work with OpenVZ VPS so only implement for non-OpenVZ
            yum -q -y install ipset ipset-devel
            sed -i 's/LF_IPSET = \"0\"/LF_IPSET = \"1\"/' /etc/csf/csf.conf
            setiplimits
        elif [[ -f /usr/sbin/ipset ]]; then
            sed -i 's/LF_IPSET = \"0\"/LF_IPSET = \"1\"/' /etc/csf/csf.conf
            setiplimits
        fi
    else
        sed -i 's/LF_IPSET = \"1\"/LF_IPSET = \"0\"/' /etc/csf/csf.conf
        sed -i 's/^DENY_IP_LIMIT = .*/DENY_IP_LIMIT = \"500\"/' /etc/csf/csf.conf
        sed -i 's/^DENY_TEMP_IP_LIMIT = .*/DENY_TEMP_IP_LIMIT = \"500\"/' /etc/csf/csf.conf
    fi
}

checkovzkernels() {
  if [[ -f /proc/user_beancounters ]]; then
    sed -i --follow-symlinks 's|installonly_limit=.*|installonly_limit=3|' /etc/yum.conf
  fi
}

checkaliases() {
  if [[ "$(grep 'centminmod-123.08centos7beta01' /root/.bashrc)" ]]; then
        sed -i 's/centminmod-123.08centos7beta01/centminmod/' /root/.bashrc
    fi
    if [[ "$(grep 'centminmod-123.08centos7beta02' /root/.bashrc)" ]]; then
        sed -i 's/centminmod-123.08centos7beta02/centminmod/' /root/.bashrc
    fi
    if [[ "$(grep 'centminmod-123.08centos7beta03' /root/.bashrc)" ]]; then
        sed -i 's/centminmod-123.08centos7beta03/centminmod/' /root/.bashrc
  fi
  if [[ "$(grep 'centminmod-123.08beta03' /root/.bashrc)" ]]; then
        sed -i 's/centminmod-123.08beta03/centminmod/' /root/.bashrc        
    fi
}

checkcmdircmd() {
  if [[ "$(grep 'cmdir=' /root/.bashrc)" || "$(grep 'centmin=' /root/.bashrc)" ]]; then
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
    chmod 0700 /usr/bin/centmin
  fi
  if [[ "$(id -u)" -ne '0' ]]; then
    if [[ "$(grep 'cmdir=' $HOME/.bashrc)" || "$(grep 'centmin=' $HOME/.bashrc)" ]]; then
      sed -i '/cmdir=/d' $HOME/.bashrc
      sed -i '/centmin=/d' $HOME/.bashrc
      rm -rf /usr/bin/cmdir
      alias cmdir="pushd ${SCRIPT_DIR}"
      echo "alias cmdir='pushd ${SCRIPT_DIR}'" >> $HOME/.bashrc
cat > "/usr/bin/centmin" << EOF
#!/bin/bash
pushd "$SCRIPT_DIR"; . ./centmin.sh
cleanup_msg() {
  exit 1
}

trap cleanup_msg SIGHUP SIGINT SIGTERM SIGTSTP
EOF
      chmod 0700 /usr/bin/centmin
    fi
  fi
}

nvcheck() {
  if [ ! -h /usr/bin/nv ]; then
    rm -rf /usr/bin/nv
    ln -s "${SCRIPT_DIR}/tools/nv.sh" /usr/bin/nv
    chmod +x /usr/bin/nv
  fi
  # nvwp: centmin.sh menu 22 WordPress vhost without prompts
  if [[ ! -h /usr/bin/nvwp && -f "${SCRIPT_DIR}/tools/nvwp.sh" ]]; then
    rm -rf /usr/bin/nvwp
    ln -s "${SCRIPT_DIR}/tools/nvwp.sh" /usr/bin/nvwp
    chmod +x /usr/bin/nvwp
  fi
}

brotli_rpm_notice() {
  # warn when Centmin Mod has withdrawn the patched brotli rpm installed here.
  # rpm queries only, cmupdate or tools/phpfpm-brotli.sh reconcile replaces it
  if [[ "$CMM_AUTOUPDATE_RUN" != y && -f "${SCRIPT_DIR}/tools/phpfpm-brotli.sh" ]] && rpm -qf --qf '%{RELEASE}\n' /usr/lib64/libbrotlidec.so.1 2>/dev/null | grep -q 'cmm[0-9]'; then
    bash "${SCRIPT_DIR}/tools/phpfpm-brotli.sh" notice
  fi
}

cmupdatecheck() {
  if [ ! -h /usr/bin/cmupdate ]; then
    rm -rf /usr/bin/cmupdate
    if [[ "$INITIALINSTALL" = [yY] && "$CENTOS_EIGHT" = '8' ]]; then
      sed -i "s|^cmupdate_branchname=.*|cmupdate_branchname=${branchname}|" "${SCRIPT_DIR}/tools/cmupdate.sh"
    fi
    ln -s "${SCRIPT_DIR}/tools/cmupdate.sh" /usr/bin/cmupdate
    chmod +x /usr/bin/cmupdate
  fi
  # cmsec: Centmin Mod security check dispatcher (CVE detection framework).
  # Symlinked unconditionally so cmupdate-distributed updates take effect
  # immediately without re-running shortcuts_install.inc (which gates on
  # SHORTCUTS=[yY] that some users disable).
  # Self-heal cases:
  #   1. dangling symlink (target removed) — replace
  #   2. wrong-target symlink (points elsewhere, e.g. previous SCRIPT_DIR
  #      after the install was relocated) — replace
  #   3. not a symlink at all — replace
  if [ -x "${SCRIPT_DIR}/tools/cmm-security/cmsec.sh" ]; then
    cmsec_target="${SCRIPT_DIR}/tools/cmm-security/cmsec.sh"
    cmsec_replace=1
    if [ -L /usr/bin/cmsec ]; then
      cmsec_current="$(readlink /usr/bin/cmsec 2>/dev/null)"
      if [ -e /usr/bin/cmsec ] && [ "$cmsec_current" = "$cmsec_target" ]; then
        cmsec_replace=0
      fi
    fi
    if [ "$cmsec_replace" -eq 1 ]; then
      rm -rf /usr/bin/cmsec
      ln -s "$cmsec_target" /usr/bin/cmsec
      chmod +x /usr/bin/cmsec
    fi
    unset cmsec_target cmsec_replace cmsec_current
  fi
}

dmotdcheck() {
  # correct /etc/profile.d/dmotd.sh to only run motd and logging on interactive ssh sessions
  # skip for non-interactive sessions like remote ssh logs that are scripted
  if [[ -f /etc/profile.d/dmotd.sh && -z "$(grep 'tty' /etc/profile.d/dmotd.sh)" ]]; then
    echo '#!/bin/bash' > /etc/profile.d/dmotd.sh
    echo "if tty -s; then if [[ \"\$(id -u)\" = '0' && -f /usr/local/bin/dmotd ]]; then /usr/local/bin/dmotd; fi; fi" >> /etc/profile.d/dmotd.sh
    echo "if tty -s; then if [[ \"\$(id -u)\" != '0' && \"\$(id -Gn | grep -wo 'wheel')\" = 'wheel' && -f /usr/local/bin/dmotd ]]; then sudo -n /usr/local/bin/dmotd 2>/dev/null; fi; fi" >> /etc/profile.d/dmotd.sh
    echo "if echo \"\$0\" | grep -E '^-' 2>&1 > /dev/null; then login='login'; else login='non-login'; fi" >> /etc/profile.d/dmotd.sh
  fi
  # wheel users: skip the banner instead of asking for a sudo password at login
  if [[ -f /etc/profile.d/dmotd.sh ]] && grep -q 'then sudo /usr/local/bin/dmotd; fi' /etc/profile.d/dmotd.sh; then
    sed -i 's|then sudo /usr/local/bin/dmotd; fi|then sudo -n /usr/local/bin/dmotd 2>/dev/null; fi|' /etc/profile.d/dmotd.sh
  fi
}

multiphpcheck() {
  if [[ -d /usr/local/nginx/conf ]] && [[ ! -f /usr/local/nginx/conf/phpfpmd/phpfpm_pool2.conf || ! -f /usr/local/nginx/conf/php-pool5.conf ]]; then
    # check to see if multiple php-fpm pool files exist and copy over if they don't
    # exist on existing server
    if [[ -f "${SCRIPT_DIR}/config/nginx/php-pool5.conf" ]]; then
      \cp -f ${SCRIPT_DIR}/config/nginx/php-pool* /usr/local/nginx/conf/
    fi
    if [[ -f "${SCRIPT_DIR}/config/nginx/phpfpmd/phpfpm_pool2.conf" && ! -f /usr/local/nginx/conf/phpfpmd/phpsocket1.conf ]]; then
      \cp -f ${SCRIPT_DIR}/config/nginx/phpfpmd/phpfpm_pool* /usr/local/nginx/conf/phpfpmd/
      if [[ "$USEEDITOR" = 'vim' ]]; then
          echo "vim /usr/local/nginx/conf/phpfpmd/phpfpm_pool2.conf" >/usr/bin/fpmconf-2 ; chmod 700 /usr/bin/fpmconf-2
          echo "vim /usr/local/nginx/conf/phpfpmd/phpfpm_pool3.conf" >/usr/bin/fpmconf-3 ; chmod 700 /usr/bin/fpmconf-3
          echo "vim /usr/local/nginx/conf/phpfpmd/phpfpm_pool4.conf" >/usr/bin/fpmconf-4 ; chmod 700 /usr/bin/fpmconf-4
          echo "vim /usr/local/nginx/conf/phpfpmd/phpfpm_pool5.conf" >/usr/bin/fpmconf-5 ; chmod 700 /usr/bin/fpmconf-5
      else
          echo "nano -w /usr/local/nginx/conf/phpfpmd/phpfpm_pool2.conf" >/usr/bin/fpmconf-2 ; chmod 700 /usr/bin/fpmconf-2
          echo "nano -w /usr/local/nginx/conf/phpfpmd/phpfpm_pool3.conf" >/usr/bin/fpmconf-3 ; chmod 700 /usr/bin/fpmconf-3
          echo "nano -w /usr/local/nginx/conf/phpfpmd/phpfpm_pool4.conf" >/usr/bin/fpmconf-4 ; chmod 700 /usr/bin/fpmconf-4
          echo "nano -w /usr/local/nginx/conf/phpfpmd/phpfpm_pool5.conf" >/usr/bin/fpmconf-5 ; chmod 700 /usr/bin/fpmconf-5    
      fi # USEEDITOR      
    fi
  fi

  if [[ -f /usr/local/nginx/conf/phpfpmd/phpfpm_pool2.conf && ! -f /usr/bin/fpmconf-2 ]]; then
    if [[ "$USEEDITOR" = 'vim' ]]; then
        echo "vim /usr/local/nginx/conf/phpfpmd/phpfpm_pool2.conf" >/usr/bin/fpmconf-2 ; chmod 700 /usr/bin/fpmconf-2
        echo "vim /usr/local/nginx/conf/phpfpmd/phpfpm_pool3.conf" >/usr/bin/fpmconf-3 ; chmod 700 /usr/bin/fpmconf-3
        echo "vim /usr/local/nginx/conf/phpfpmd/phpfpm_pool4.conf" >/usr/bin/fpmconf-4 ; chmod 700 /usr/bin/fpmconf-4
        echo "vim /usr/local/nginx/conf/phpfpmd/phpfpm_pool5.conf" >/usr/bin/fpmconf-5 ; chmod 700 /usr/bin/fpmconf-5
    else
        echo "nano -w /usr/local/nginx/conf/phpfpmd/phpfpm_pool2.conf" >/usr/bin/fpmconf-2 ; chmod 700 /usr/bin/fpmconf-2
        echo "nano -w /usr/local/nginx/conf/phpfpmd/phpfpm_pool3.conf" >/usr/bin/fpmconf-3 ; chmod 700 /usr/bin/fpmconf-3
        echo "nano -w /usr/local/nginx/conf/phpfpmd/phpfpm_pool4.conf" >/usr/bin/fpmconf-4 ; chmod 700 /usr/bin/fpmconf-4
        echo "nano -w /usr/local/nginx/conf/phpfpmd/phpfpm_pool5.conf" >/usr/bin/fpmconf-5 ; chmod 700 /usr/bin/fpmconf-5    
    fi # USEEDITOR  
  fi  
}

mjemalloc() {
    if [ -f /usr/bin/mysqladmin ] || [ -f /usr/bin/mariadb-admin ]; then
      JEMALLOC_MARIADBVER=$(${ALIAS_MYSQLADMIN} -V | awk '{print $5}' | sed -e 's|,||g' -e 's|-||g' -e 's|MariaDB||' | cut -d . -f1,2)
    fi
    if [[ "$JEMALLOC_MARIADBVER" = 10.[56] ]]; then
      jemalloc_mariadb_bin='mariadbd'
    elif [[ "$JEMALLOC_MARIADBVER" = 10.4 ]]; then
      jemalloc_mariadb_bin='mysqld'
    fi
    if [[ "$MARIADB_JEMALLOC" = [yY] && -f /usr/lib64/libjemalloc.so.1 && "$(${ALIAS_MYSQLADMIN} var | grep 'version_malloc_library' | tr -s ' ' | grep -o 'jemalloc')" != 'jemalloc' ]]; then
      if [[ "$JEMALLOC_MARIADBVER" = 10.[456] ]]; then
        echo "MariaDB ver: $JEMALLOC_MARIADBVER"
        # only for MariaDB 10.4, 10.5 and 10.6 or higher as they switched back to system glibc
        # MariaDB 10.3 and early used jemalloc by default
        if [[ ! "$(lsof -p $(pidof $jemalloc_mariadb_bin) | grep 'jemalloc')" ]]; then
          echo "Switching MariaDB to jemalloc malloc method"
          echo -e "[Service]\nEnvironment=\"LD_PRELOAD=/usr/lib64/libjemalloc.so.1\"" > /etc/systemd/system/mariadb.service.d/jemalloc.conf
        # else
        #   echo "jemalloc malloc method already detected"
        #   lsof -p $(pidof $jemalloc_mariadb_bin) | grep 'jemalloc'
          echo
          echo "You need to manually restart MariaDB MySQL service"
          echo "for changes to take effect"
        fi
      fi
    elif [[ "$MARIADB_JEMALLOC" != [yY] && -f /etc/systemd/system/mariadb.service.d/jemalloc.conf && "$(lsof -p $(pidof $jemalloc_mariadb_bin) | grep 'jemalloc')" ]]; then
      echo "Switching MariaDB from jemalloc to system glibc malloc default method"
      rm -f /etc/systemd/system/mariadb.service.d/jemalloc.conf
      echo "You need to manually restart MariaDB MySQL service"
      echo "for changes to take effect"
    fi
}

fixlogrotate() {
  if [ -f /etc/logrotate.d/nginx ]; then
  if [[ -z "$(grep 'maxsize' /etc/logrotate.d/nginx)" || -z "$(grep 'su nginx nginx' /etc/logrotate.d/nginx)" || -z "$(grep -E 'create[[:space:]]+[0-9]{3,4}[[:space:]]+nginx[[:space:]]+nginx' /etc/logrotate.d/nginx)" ]]; then
    local USE_ZSTD='n'
    if grep -q 'compresscmd /usr/local/bin/zstd' /etc/logrotate.d/nginx; then
      USE_ZSTD='y'
    fi
  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    VARDFSIZE=$(df --output=avail /var | tail -1)
  else
    VARDFSIZE=$(df -P /var | tail -1 | awk '{print $4}')
  fi
if [[ "$TOTALMEM" -le '1153433' || "$VARDFSIZE" -le '10485760' ]]; then
  if [[ "$USE_ZSTD" = 'y' ]]; then
cat > "/etc/logrotate.d/nginx" <<END
/var/log/nginx/*.log /usr/local/nginx/logs/*.log /var/log/nginx/*.json /usr/local/nginx/logs/*.json {
        daily
        dateext
        missingok
        rotate 10
        maxsize 500M
        compress
        delaycompress
        compresscmd /usr/local/bin/zstd
        uncompresscmd /usr/local/bin/unzstd
        compressoptions -9 --long -T0
        compressext .zst
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null) 2>/dev/null || true
        endscript
}

/home/nginx/domains/*/log/*.log /home/nginx/domains/*/log/*.json {
        su nginx nginx
        create 0644 nginx nginx
        daily
        dateext
        missingok
        rotate 10
        maxsize 500M
        compress
        delaycompress
        compresscmd /usr/local/bin/zstd
        uncompresscmd /usr/local/bin/unzstd
        compressoptions -9 --long -T0
        compressext .zst
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null) 2>/dev/null || true
        endscript
}
END
  else
cat > "/etc/logrotate.d/nginx" <<END
/var/log/nginx/*.log /usr/local/nginx/logs/*.log /var/log/nginx/*.json /usr/local/nginx/logs/*.json {
        daily
        dateext
        missingok
        rotate 10
        maxsize 500M
        compress
        delaycompress
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null) 2>/dev/null || true
        endscript
}

/home/nginx/domains/*/log/*.log /home/nginx/domains/*/log/*.json {
        su nginx nginx
        create 0644 nginx nginx
        daily
        dateext
        missingok
        rotate 10
        maxsize 500M
        compress
        delaycompress
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null) 2>/dev/null || true
        endscript
}
END
  fi
else
  if [[ "$USE_ZSTD" = 'y' ]]; then
cat > "/etc/logrotate.d/nginx" <<END
/var/log/nginx/*.log /usr/local/nginx/logs/*.log /var/log/nginx/*.json /usr/local/nginx/logs/*.json {
        daily
        dateext
        missingok
        rotate 10
        compress
        delaycompress
        compresscmd /usr/local/bin/zstd
        uncompresscmd /usr/local/bin/unzstd
        compressoptions -9 --long -T0
        compressext .zst
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null) 2>/dev/null || true
        endscript
}

/home/nginx/domains/*/log/*.log /home/nginx/domains/*/log/*.json {
        su nginx nginx
        create 0644 nginx nginx
        daily
        dateext
        missingok
        rotate 10
        compress
        delaycompress
        compresscmd /usr/local/bin/zstd
        uncompresscmd /usr/local/bin/unzstd
        compressoptions -9 --long -T0
        compressext .zst
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null) 2>/dev/null || true
        endscript
}
END
  else
cat > "/etc/logrotate.d/nginx" <<END
/var/log/nginx/*.log /usr/local/nginx/logs/*.log /var/log/nginx/*.json /usr/local/nginx/logs/*.json {
        daily
        dateext
        missingok
        rotate 10
        compress
        delaycompress
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null) 2>/dev/null || true
        endscript
}

/home/nginx/domains/*/log/*.log /home/nginx/domains/*/log/*.json {
        su nginx nginx
        create 0644 nginx nginx
        daily
        dateext
        missingok
        rotate 10
        compress
        delaycompress
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null) 2>/dev/null || true
        endscript
}
END
  fi
fi
    if [[ "$NGINX_LOGROTATE_DOMAIN_SU_FIXNEEDED" -eq 1 ]]; then
      echo "one time fix for skipped nginx logrotate"
      logrotate -f /etc/logrotate.d/nginx >/dev/null 2>&1
      unset NGINX_LOGROTATE_DOMAIN_SU_FIXNEEDED
    fi
    if [[ "${NGINX_LOGROTATE_DOMAIN_CREATE_FIXNEEDED:-0}" -eq 1 ]]; then
      echo "one time fix for nginx logrotate create directive"
      logrotate -f /etc/logrotate.d/nginx >/dev/null 2>&1
      unset NGINX_LOGROTATE_DOMAIN_CREATE_FIXNEEDED
    fi
  fi
  fi

  if [ -f /etc/logrotate.d/php-fpm ]; then
  if [[ -z "$(grep '\$' /etc/logrotate.d/php-fpm)" || -z "$(grep 'maxsize' /etc/logrotate.d/php-fpm)" ]]; then

  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    VARDFSIZE=$(df --output=avail /var | tail -1)
  else
    VARDFSIZE=$(df -P /var | tail -1 | awk '{print $4}')
  fi

if [[ "$TOTALMEM" -le '1153433' || "$VARDFSIZE" -le '10485760' ]]; then
cat > "/etc/logrotate.d/php-fpm" <<END
/var/log/php-fpm/*.log {
        daily
        dateext
        missingok
        rotate 10
        maxsize 500M
        compress
        delaycompress
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat $PHP_PID_PATH 2>/dev/null) 2>/dev/null || true
        endscript            
}
END
else
cat > "/etc/logrotate.d/php-fpm" <<END
/var/log/php-fpm/*.log {
        daily
        dateext
        missingok
        rotate 10
        compress
        delaycompress
        notifempty
        postrotate
        /bin/kill -SIGUSR1 \$(cat $PHP_PID_PATH 2>/dev/null) 2>/dev/null || true
        endscript            
}
END
fi
  fi
  fi

if [[ ! -f /etc/logrotate.d/mysql || ! -f /etc/logrotate.d/mysql-slowlog || ! -f /var/log/mysqld.log ]]; then
  funct_logmysqlrotate silent
fi

if [[ -f /etc/logrotate.d/mysql && ! "$(grep 'dateext' /etc/logrotate.d/mysql)" ]]; then
  funct_logmysqlrotate silent
fi
}

csf_distftp() {
  if [ -f /etc/csf/csf.conf ]; then
    # raise LF_DISTFTP = 40 & LF_DISTFTP_UNIQ = 40
    if [[ ! "$(grep 'LF_DISTFTP = "40"' /etc/csf/csf.conf)" ]]; then
      sed -i 's/LF_DISTFTP = .*/LF_DISTFTP = \"40\"/g' /etc/csf/csf.conf
    fi
    if [[ ! "$(grep 'LF_DISTFTP_UNIQ = "40"' /etc/csf/csf.conf)" ]]; then
      sed -i 's/LF_DISTFTP_UNIQ = .*/LF_DISTFTP_UNIQ = \"40\"/g' /etc/csf/csf.conf
      csf -ra >/dev/null 2>&1
    fi
  fi
}

pureftpdupdates() {
  # cpcheck runs before centmin.sh sources custom_config.inc, so the in-memory
  # PUREFTPD_DISABLED is still its default here. Read the persisted value
  # directly (only this one var - sourcing the whole file mid-cpcheck would
  # override other variables cpcheck relies on being at their defaults).
  local pureftpd_disabled_persist='n'
  if [ -f /etc/centminmod/custom_config.inc ]; then
    pureftpd_disabled_persist=$(awk -F= '/^[[:space:]]*PUREFTPD_DISABLED=/ {v=$2; sub(/#.*/,"",v); gsub(/[ \t"'"'"']/,"",v); print v}' /etc/centminmod/custom_config.inc | tail -1)
    [ -z "$pureftpd_disabled_persist" ] && pureftpd_disabled_persist='n'
  fi
  # when pure-ftpd is disabled, skip all pure-ftpd config/cert/port maintenance
  # (this function otherwise restarts the disabled service every menu pass)
  if [[ "$pureftpd_disabled_persist" = [yY] ]]; then
    return 0
  fi
  if [ -f /etc/pure-ftpd/pure-ftpd.conf ]; then
    if [ "$SECOND_IP" ]; then
      CNIP="$SECOND_IP"
    else
      CNIP=$(echo "$VPS_GEOIPCHECK" | jq -r '.ip')
    fi
    # disable anonymous logins by default
    CHECKPFTPD_ANON=$(grep 'NoAnonymous                 no' /etc/pure-ftpd/pure-ftpd.conf)
    if [ "$CHECKPFTPD_ANON" ]; then
      sed -i 's|NoAnonymous                 no|NoAnonymous                 yes|' /etc/pure-ftpd/pure-ftpd.conf
      if [[ "$(ps aufx | grep pure-ftpd | grep -v grep | grep pure-ftpd  >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cmservice_if_enabled pure-ftpd restart >/dev/null 2>&1
      fi
      echo
      echo "disable pure-ftpd annonymous logins"
      echo
    fi
    # auto updates
    # raise max number of concurrent ftp connections from 50/2 to 20010/2
    CHECKPFTPD_PASSIVEPORTS=$(grep '^PassivePortRange    3000 3050' /etc/pure-ftpd/pure-ftpd.conf)
    CHECKPFTPD_MAXCLIENTS=$(grep '^MaxClientsNumber            1000' /etc/pure-ftpd/pure-ftpd.conf)
    if [ "$CHECKPFTPD_PASSIVEPORTS" ]; then
     sed -i 's/^PassivePortRange    3000 3050/PassivePortRange    30001 50011/' /etc/pure-ftpd/pure-ftpd.conf
    fi
    if [ ! "$CHECKPFTPD_MAXCLIENTS" ]; then
      sed -i 's|^MaxClientsNumber .*|MaxClientsNumber            1000|' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's|^MaxClientsPerIP .*|MaxClientsPerIP             500|' /etc/pure-ftpd/pure-ftpd.conf
    fi
      if [[ "$(ps aufx | grep pure-ftpd | grep -v grep | grep pure-ftpd  >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cmservice_if_enabled pure-ftpd restart >/dev/null 2>&1
      fi
      # echo
      # echo "increasing pure-ftpd passive port range"
      # echo
    CHECKCSF_PASSIVEPORTS=$(grep '3000:3050' /etc/csf/csf.conf)
    if [ "$CHECKCSF_PASSIVEPORTS" ]; then
      sed -i 's/3000:3050/30001:50011/' /etc/csf/csf.conf
      csf -ra >/dev/null 2>&1
      echo
      echo "adjusting pure-ftpd passive port range for CSF Firewall"
      echo
    fi  
  fi
  if [ ! -d /etc/ssl/private ]; then
    mkdir -p /etc/ssl/private
  fi
  if [[ "$INITIALINSTALL" != [yY] && ! -f /etc/ssl/private/pure-ftpd-dhparams.pem ]]; then
    echo "pure-ftpd: one time setup /etc/ssl/private/pure-ftpd-dhparams.pem file"
    echo "may take a while to create..."
    openssl dhparam -out /etc/ssl/private/pure-ftpd-dhparams.pem 2048 >/dev/null 2>&1
    echo "pure-ftpd: /etc/ssl/private/pure-ftpd-dhparams.pem created"
    if [[ "$PUREFTPD_DISABLED" != [yY] && "$(ps aufx | grep pure-ftpd | grep -v grep | grep pure-ftpd  >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
      cmservice_if_enabled pure-ftpd restart >/dev/null 2>&1
    elif [[ "$PUREFTPD_DISABLED" != [yY] && "$(ps aufx | grep pure-ftpd | grep -v grep | grep pure-ftpd  >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
      cmservice_if_enabled pure-ftpd restart >/dev/null 2>&1
    fi
  fi
  if [[ "$INITIALINSTALL" != [yY] && -f /etc/pki/pure-ftpd/pure-ftpd.pem && "$(openssl x509 -in /etc/pki/pure-ftpd/pure-ftpd.pem -text -noout | grep '1024 bit')" ]]; then
    echo "pure-ftpd: update & re-create 2048bit /etc/pki/pure-ftpd/pure-ftpd.pem file for $CNIP"
    openssl req -x509 -days 7300 -sha256 -nodes -subj "/C=US/ST=California/L=Los Angeles/O=Default Company Ltd/CN=$CNIP" -newkey rsa:2048 -keyout /etc/pki/pure-ftpd/pure-ftpd.pem -out /etc/pki/pure-ftpd/pure-ftpd.pem >/dev/null 2>&1
    echo "pure-ftpd: /etc/pki/pure-ftpd/pure-ftpd.pem created"
    if [[ "$(ps aufx | grep pure-ftpd | grep -v grep | grep pure-ftpd  >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
      cmservice_if_enabled pure-ftpd restart >/dev/null 2>&1
    fi
  elif [[ "$INITIALINSTALL" != [yY] && ! -f /etc/pki/pure-ftpd/pure-ftpd.pem ]]; then
    echo "pure-ftpd: create 2048bit /etc/pki/pure-ftpd/pure-ftpd.pem file for $CNIP"
    openssl req -x509 -days 7300 -sha256 -nodes -subj "/C=US/ST=California/L=Los Angeles/O=Default Company Ltd/CN=$CNIP" -newkey rsa:2048 -keyout /etc/pki/pure-ftpd/pure-ftpd.pem -out /etc/pki/pure-ftpd/pure-ftpd.pem >/dev/null 2>&1
    echo "pure-ftpd: /etc/pki/pure-ftpd/pure-ftpd.pem created"
    if [[ "$(ps aufx | grep pure-ftpd | grep -v grep | grep pure-ftpd  >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
      cmservice_if_enabled pure-ftpd restart >/dev/null 2>&1
    fi
  fi
  # fix bug https://community.centminmod.com/posts/71920/
  if [[ "$INITIALINSTALL" != [yY] && -f /etc/pure-ftpd/pure-ftpd.conf ]]; then
    check_pureftpd_verboselog=$(awk '/VerboseLog/ {print $2}' /etc/pure-ftpd/pure-ftpd.conf)
    check_pureftpd_tls=$(awk '/^TLS / {print $2}' /etc/pure-ftpd/pure-ftpd.conf)
    check_pureftpd_portrange=$(awk '/PassivePortRange / {print $3}' /etc/pure-ftpd/pure-ftpd.conf)
    # echo "check_pureftpd_tls = $check_pureftpd_tls"
    # echo "check_pureftpd_verboselog = $check_pureftpd_verboselog"
    # echo "check_pureftpd_portrange = $check_pureftpd_portrange"
    
    if [[ "$check_pureftpd_tls" != '2' || "$check_pureftpd_verboselog" != 'yes' ]] && [[ "$check_pureftpd_portrange" != '50011' ]]; then
      echo "fix pure-ftpd updated configuration"
      echo "https://community.centminmod.com/posts/71920/"
      echo "backup existing config at /etc/pure-ftpd/pure-ftpd.conf.backup.$DT"
      # backup original /etc/pure-ftpd/pure-ftpd.conf
      cp -a /etc/pure-ftpd/pure-ftpd.conf "/etc/pure-ftpd/pure-ftpd.conf.backup.$DT"
      # tweak /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's/# UnixAuthentication  /UnixAuthentication  /' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's/VerboseLog .*/VerboseLog yes/' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's|# PureDB user |# PureDB-user |' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's/# PureDB .*/PureDB                        \/etc\/pure-ftpd\/pureftpd.pdb/' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's/# CreateHomeDir .*/CreateHomeDir               yes/' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's/# TLS .*/TLS                      2/' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's/# PassivePortRange .*/PassivePortRange    30001 50011/' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's/^PassivePortRange    3000 3050/PassivePortRange    30001 50011/' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's|MaxClientsNumber .*|MaxClientsNumber            1000|' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's|MaxClientsPerIP .*|MaxClientsPerIP             500|' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's|NoAnonymous .*|NoAnonymous                 yes|' /etc/pure-ftpd/pure-ftpd.conf
      # fix default file/directory permissions
      sed -i 's/Umask .*/Umask                       137:027/' /etc/pure-ftpd/pure-ftpd.conf
      sed -i 's|# TLSCipherSuite .*|TLSCipherSuite               HIGH|' /etc/pure-ftpd/pure-ftpd.conf
      sdiff -s -w200 /etc/pure-ftpd/pure-ftpd.conf "/etc/pure-ftpd/pure-ftpd.conf.backup.$DT"
      cat /etc/pure-ftpd/pure-ftpd.conf | grep -E 'UnixAuthentication|VerboseLog|PureDB |CreateHomeDir|TLS|PassivePortRange|TLSCipherSuite|MaxClientsNumber|MaxClientsPerIP|NoAnonymous|Umask'
      if [[ "$(ps aufx | grep pure-ftpd | grep -v grep | grep pure-ftpd  >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cmservice_if_enabled pure-ftpd restart >/dev/null 2>&1
      fi
    fi
  fi
}

redisupdates() {
  # Only run on CentOS 7 systems
  if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
    # Check if Redis is installed
    if rpm -q redis >/dev/null 2>&1; then
      # Get current Redis version
      CURRENT_REDIS_VER=$(redis-server --version 2>/dev/null | awk '{print $3}' | cut -d'=' -f2)

      if [[ -n "$CURRENT_REDIS_VER" ]]; then
        # Convert versions to integers for proper comparison (7.2.11 -> 7002011)
        CURRENT_REDIS_INT=$(redis_version_to_int "$CURRENT_REDIS_VER")
        TARGET_REDIS_INT=$(redis_version_to_int "7.2.11")

        # Only update if current version is less than 7.2.11
        if [[ $CURRENT_REDIS_INT -lt $TARGET_REDIS_INT ]]; then
          echo "Updating Redis from $CURRENT_REDIS_VER to 7.2.11..."
          echo "Details https://community.centminmod.com/threads/29537/"

          # Download RPMs directly to DIR_TMP
          wget -q -O "$DIR_TMP/redis-7.2.11-1.el7.x86_64.rpm" ${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/redis/el7/redis-7.2.11-1.el7.x86_64.rpm
          wget -q -O "$DIR_TMP/redis-devel-7.2.11-1.el7.x86_64.rpm" ${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/redis/el7/redis-devel-7.2.11-1.el7.x86_64.rpm

          # Install Redis 7.2.11 with full paths
          yum -y -q localinstall "$DIR_TMP/redis-7.2.11-1.el7.x86_64.rpm" "$DIR_TMP/redis-devel-7.2.11-1.el7.x86_64.rpm"

          # Cleanup with full paths
          rm -f "$DIR_TMP/redis-7.2.11-1.el7.x86_64.rpm" "$DIR_TMP/redis-devel-7.2.11-1.el7.x86_64.rpm"

          echo "Redis updated to 7.2.11 successfully"
        fi
      fi
    fi
  fi
}

leupdates() {
  # update .well-known content-type
  if [ -f /usr/local/nginx/conf/staticfiles.conf ]; then
   CHECKCONTENTTYPE=$(grep 'application/jose+json' /usr/local/nginx/conf/staticfiles.conf)
   if [ "$CHECKCONTENTTYPE" ]; then
      sed -i "s|application\/jose+json|text\/plain|" /usr/local/nginx/conf/staticfiles.conf
   fi
   WELLKNOWN_CHECK=$(grep '.well-known' /usr/local/nginx/conf/staticfiles.conf)
   if [ ! "$WELLKNOWN_CHECK" ]; then
      { echo -e "    # prepare for letsencrypt\n    # https://community.centminmod.com/posts/17774/\n    location ~ /.well-known { location ~ /.well-known/acme-challenge/(.*) { more_set_headers    "Content-Type: text/plain"; } }\n"; cat /usr/local/nginx/conf/staticfiles.conf; } > /usr/local/nginx/conf/staticfiles.conf.tmp
      mv -f /usr/local/nginx/conf/staticfiles.conf.tmp /usr/local/nginx/conf/staticfiles.conf
   fi
  fi
}

memcachedupdatechecks() {
  # 1.4.25 added options https://community.centminmod.com/threads/memcached-1-4-25-released.5007/
  if [[ "$CENTOS_SEVEN" -eq '7' && "$INITIALINSTALL" != [yY] ]]; then
    if [ -f /etc/init.d/memcached ]; then
      if [[ -z "$(grep 'MEM_CURVER' /etc/init.d/memcached)" ]]; then
        if [[ -f "${SCRIPT_DIR}/config/memcached/memcached1425.patch" && -f /etc/init.d/memcached ]]; then
          \cp -f "${SCRIPT_DIR}/config/memcached/memcached1425.patch" /etc/init.d/memcached1425.patch
          pushd /etc/init.d/
          patch -s < memcached1425.patch >/dev/null 2>&1
          rm -rf memcached1425.patch
          popd
        fi
      fi
      if [[ -z "$(grep 'modern' /etc/init.d/memcached)" ]]; then
        if [[ -f "${SCRIPT_DIR}/config/memcached/memcached1426.patch" && -f /etc/init.d/memcached ]]; then
          \cp -f "${SCRIPT_DIR}/config/memcached/memcached1426.patch" /etc/init.d/memcached1426.patch
          pushd /etc/init.d/
          patch -s < memcached1426.patch >/dev/null 2>&1
          rm -rf memcached1426.patch
          popd
        fi
      fi
      if [ ! "$(grep -w 'memcached' /etc/passwd)" ]; then
        echo "Update memcached server setup"
        echo "Adding memcached user/group and adding to nginx group"
        adduser -s /sbin/nologin -M memcached >/dev/null
        usermod -G nginx memcached >/dev/null
        id memcached
        SOCKETPATCH=y
      elif [[ "$(grep -w 'memcached' /etc/passwd)" && "$(grep -w 'nginx' /etc/passwd)" ]]; then
        if [[ "$(id memcached | grep -o nginx)" != 'nginx' ]]; then
          usermod -G nginx memcached >/dev/null
          id memcached
          SOCKETPATCH=y
        fi
      fi
      if [[ "$(grep -w "USER=nobody" /etc/init.d/memcached)" && "$SOCKETPATCH" = [Yy] ]]; then
          echo "Changing memcached server user from nobody to memcached"
          sed -i 's|USER=nobody|USER=memcached|' /etc/init.d/memcached
          grep -w "USER=memcached" /etc/init.d/memcached
          echo "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch"
          if [[ -f "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch" && -f /etc/init.d/memcached ]]; then
              \cp -f "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch" /etc/init.d/memcached-socketfix.patch
              pushd /etc/init.d/
              patch -s < memcached-socketfix.patch >/dev/null 2>&1
              rm -rf memcached-socketfix.patch
              if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
                systemctl daemon-reload
              fi
              if [ "$(ps -C memcached | grep -w memcached)" ] && ! cmservice_disabled memcached; then
                  /usr/bin/memcachedstop >/dev/null
                  /usr/bin/memcachedstart >/dev/null
              fi
              popd
          fi
      elif [[ "$SOCKETPATCH" = [Yy] ]]; then
          echo "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch"
          if [[ -f "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch" && -f /etc/init.d/memcached ]]; then
              \cp -f "${SCRIPT_DIR}/config/memcached/memcached-socketfix.patch" /etc/init.d/memcached-socketfix.patch
              pushd /etc/init.d/
              patch -s < memcached-socketfix.patch >/dev/null 2>&1
              rm -rf memcached-socketfix.patch
              if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
                systemctl daemon-reload
              fi
              if [ "$(ps -C memcached | grep -w memcached)" ] && ! cmservice_disabled memcached; then
                  /usr/bin/memcachedstop >/dev/null
                  /usr/bin/memcachedstart >/dev/null
              fi
              popd
          fi
      fi
      if [[ ! "$(grep -w '\-a 0766' /etc/init.d/memcached)" ]]; then
        sed -i 's|0775|0766|g' /etc/init.d/memcached
      fi # 766 fix
    fi # init.d check
  fi
}

cronpathadjust() {
  # if [[ "$INITIALINSTALL" = [yY] ]]; then
    # append /usr/local/bin to /etc/crontab PATH variable for /usr/local/bin/php to work
    if [ -f /etc/crontab ]; then
      # only a PATH line counts: a job line can name a program in /usr/local/bin too
      if grep '^[[:space:]]*PATH=/sbin:/bin:/usr/sbin:/usr/bin' /etc/crontab | grep -qv '/usr/local/bin'; then
        # echo "adjust /etc/crontab \$PATH for /usr/local/bin support"
        sed -i '\|/usr/local/bin|! s|^\([[:space:]]*PATH=/sbin:/bin:/usr/sbin:/usr/bin\)|\1:/usr/local/bin|' /etc/crontab &&
          cmservice crond restart >/dev/null 2>&1
      fi
    fi
  # fi
}

crontabdisable_r() {
  if [[ ! "$(grep -w 'crontab \(\)' /root/.bashrc)" ]]; then
    # disable crontab -r commmand https://community.centminmod.com/threads/strange-cancellation-of-the-cron.14059/#post-59929
    echo 'crontab () { [[ $@ =~ -[iel]*r ]] && echo '"r" not allowed' || command crontab "$@" ;}' >> /root/.bashrc
  fi
  if [[ "$(id -u)" -ne '0' ]]; then
    if [[ ! "$(grep -w 'crontab \(\)' $HOME/.bashrc)" ]]; then
      # disable crontab -r commmand https://community.centminmod.com/threads/strange-cancellation-of-the-cron.14059/#post-59929
      echo 'crontab () { [[ $@ =~ -[iel]*r ]] && echo '"r" not allowed' || command crontab "$@" ;}' >> $HOME/.bashrc
    fi
  fi
}

xpowerby() {
  # add x-powered-by header check
  if [ -f /usr/local/nginx/conf/nginx.conf ]; then
  XPB_CHECKA=$(grep 'more_set_headers "Server: nginx";' /usr/local/nginx/conf/nginx.conf)
  XPB_CHECKB=$(grep 'more_set_headers "X-Powered-By: centminmod";' /usr/local/nginx/conf/nginx.conf)
  XPB_CHECKC=$(grep 'more_set_headers "Server: nginx centminmod";' /usr/local/nginx/conf/nginx.conf)
  if [[ "$XPB_CHECKA" ]]; then
    sed -i "s|^more_set_headers \"Server: nginx\";|more_set_headers \"Server: nginx\";\nmore_set_headers \"X-Powered-By: centminmod\";|" /usr/local/nginx/conf/nginx.conf
  elif [[ -z "$XPB_CHECKB" ]]; then
    if [[ "$XPB_CHECKC" ]]; then
      sed -i "s|^more_set_headers \"Server: nginx centminmod\";|more_set_headers \"Server: nginx centminmod\";\nmore_set_headers \"X-Powered-By: centminmod\";|" /usr/local/nginx/conf/nginx.conf
    else
      sed -i "s|include \/usr\/local\/nginx\/conf\/vts_http.conf;|more_set_headers \"X-Powered-By: centminmod\";\n\ninclude \/usr\/local\/nginx\/conf\/vts_http.conf;|" /usr/local/nginx/conf/nginx.conf
    fi
  fi
  fi
}

pathfixes() {
  if [[ -z "$(grep '\$PATH:' /root/.bashrc)" ]]; then
    # sed -i "s|export PATH=\"\/usr\/lib64\/ccache|export PATH=\"\$PATH:\/usr\/lib64\/ccache|" /root/.bashrc
    sed -i 's|export PATH=.*|export PATH="\$PATH:\/usr\/lib64\/ccache:\/usr\/local\/sbin:\/usr\/local\/bin:\/sbin:\/bin:\/usr\/sbin:\/usr\/bin:\/root\/bin"|' /root/.bashrc
  fi
  if [[ "$(id -u)" -ne '0' ]]; then
    if [[ -z "$(grep '\$PATH:' $HOME/.bashrc)" ]]; then
      # sed -i "s|export PATH=\"\/usr\/lib64\/ccache|export PATH=\"\$PATH:\/usr\/lib64\/ccache|" $HOME/.bashrc
      sed -i 's|export PATH=.*|export PATH="\$PATH:\/usr\/lib64\/ccache:\/usr\/local\/sbin:\/usr\/local\/bin:\/sbin:\/bin:\/usr\/sbin:\/usr\/bin:\/root\/bin"|' $HOME/.bashrc
    fi
  fi
  # for sudo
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
}

sshdfixes() {
  # forgot line break in sshd_config for centos 6.x systems
  # centos 6.x openssh 5.3p1 backported ecdsa keys support but
  # not configured out of the box https://community.centminmod.com/posts/19702/
  # this sets up ecdh-sha2-* key exchange support but setup without a line break
  # this fixes it
  if [[ "$(grep 'UseDNS noKexAlgorithms' /etc/ssh/sshd_config)" ]]; then
    sed -i 's|UseDNS noKexAlgorithms|UseDNS no\nKexAlgorithms|' /etc/ssh/sshd_config
  fi
  if [[ "$CENTOS_SEVEN" -eq '7' && "$(grep -E '^PrintMotd noKexAlgorithms' /etc/ssh/sshd_config)" ]]; then
    # fix https://community.centminmod.com/posts/75607/
    sed -i 's|^PrintMotd noKexAlgorithms|PrintMotd no\nKexAlgorithms|' /etc/ssh/sshd_config
  fi
}

auto_gitupdate() {
  # if centmin mod code install directory has been setup
  # with git environment via centmin.sh menu option 23
  # submenu option 1, then allow centmin.sh to auto update
  # the centmin mod code at /usr/local/src/centminmod
  # silently in background
  if [[ -d "${SCRIPT_DIR}/.git" && "$AUTO_GITUPDATE" = [yY] ]]; then
    cd ${SCRIPT_DIR}
    # totally silence the output
    if [ -r "${SCRIPT_DIR}/inc/git_sync.inc" ]; then
      . "${SCRIPT_DIR}/inc/git_sync.inc"
      _cmm_git_sync_impl "${branchname}" "${SCRIPT_DIR}" &> /dev/null
    else
      # Legacy silent path — --ff-only turns the silent fatal-error into a
      # silent no-op on rebase divergence. Self-heals once inc/git_sync.inc lands.
      git stash -q &> /dev/null
      git fetch -q &> /dev/null
      git pull --ff-only -q &> /dev/null
    fi
  fi
}

figletcheck() {
    if [[ "$CENTOS_TEN" -ne '10' ]]; then
        if [[ ! -f "$(rpm -ql figlet | grep 'bin/figlet')" && -f /etc/yum.repos.d/epel.repo ]]; then
            time $YUMDNFBIN -y -q install figlet${DISABLEREPO_DNF}
        fi
    fi
}

maintenance_confcheck() {
  if [ ! -f /usr/local/nginx/conf/sitestatus.conf ]; then
    if [[ -f "${SCRIPT_DIR}/config/nginx/sitestatus.conf" && -d /usr/local/nginx/conf ]]; then
      \cp -f "${SCRIPT_DIR}/config/nginx/sitestatus.conf" /usr/local/nginx/conf/sitestatus.conf
    fi
  fi
  if [ ! -f /usr/local/nginx/conf/maintenance.conf ]; then
    if [[ -f "${SCRIPT_DIR}/config/nginx/maintenance.conf" && -d /usr/local/nginx/conf ]]; then
      \cp -f "${SCRIPT_DIR}/config/nginx/maintenance.conf" /usr/local/nginx/conf/maintenance.conf
    fi
  fi
  if [ ! -f /usr/local/nginx/conf/503include-main.conf ]; then
    if [[ -f "${SCRIPT_DIR}/config/nginx/503include-main.conf" && -d /usr/local/nginx/conf ]]; then
      \cp -f "${SCRIPT_DIR}/config/nginx/503include-main.conf" /usr/local/nginx/conf/503include-main.conf
    fi
  fi
  if [ ! -f /usr/local/nginx/conf/503include-only.conf ]; then
    if [[ -f "${SCRIPT_DIR}/config/nginx/503include-only.conf" && -d /usr/local/nginx/conf ]]; then
      \cp -f "${SCRIPT_DIR}/config/nginx/503include-only.conf" /usr/local/nginx/conf/503include-only.conf
    fi
  fi
  # optional templates no vhost includes by default (MCP/LLM proxy) and the
  # empty AI crawler maps botlimit.conf includes: copy when missing, never
  # overwrite (tools/nginx-aicrawlers.sh fills the aicrawlers/ files)
  for ngx_optconf in mcp_proxy.conf mcp_proxy_http.conf aicrawlers/aicrawlers_ua.conf aicrawlers/aicrawlers_ip.conf; do
    if [[ ! -f "/usr/local/nginx/conf/${ngx_optconf}" && -f "${SCRIPT_DIR}/config/nginx/${ngx_optconf}" && -d /usr/local/nginx/conf ]]; then
      mkdir -p "$(dirname "/usr/local/nginx/conf/${ngx_optconf}")"
      \cp -f "${SCRIPT_DIR}/config/nginx/${ngx_optconf}" "/usr/local/nginx/conf/${ngx_optconf}"
    fi
  done
  if [ ! -f /usr/bin/sitestatus ]; then
    if [[ -f "${SCRIPT_DIR}/tools/sitestatus.sh" && -d /usr/local/nginx/conf ]]; then
      \cp -f "${SCRIPT_DIR}/tools/sitestatus.sh" /usr/bin/sitestatus
      chmod +x /usr/bin/sitestatus
      MCONF_CHECK=$(grep 'maintenance.conf' /usr/local/nginx/conf/nginx.conf)
      if [[ -z "$MCONF_CHECK" ]]; then
            sed -i 's/include \/usr\/local\/nginx\/conf\/geoip.conf;/include \/usr\/local\/nginx\/conf\/geoip.conf;\ninclude \/usr\/local\/nginx\/conf\/maintenance.conf;\n/g' /usr/local/nginx/conf/nginx.conf
      fi
    fi
  elif [[ -f "${SCRIPT_DIR}/tools/sitestatus.sh" ]] && ! cmp -s "${SCRIPT_DIR}/tools/sitestatus.sh" /usr/bin/sitestatus; then
    # menu 4/5 maintenance relies on the current reload and error returning version;
    # replace by rename so a running sitestatus never reads a half-written script
    \cp -f "${SCRIPT_DIR}/tools/sitestatus.sh" /usr/bin/sitestatus.new && chmod +x /usr/bin/sitestatus.new && mv -f /usr/bin/sitestatus.new /usr/bin/sitestatus
  fi
}

ngxmodule_cleanups() {
  # clean ups
  if [ -f "$DIR_TMP/nginx-develkit_v0.2.19.tar.gz" ]; then
    rm -rf "$DIR_TMP/nginx-develkit_v0.2.19.tar.gz"
  fi
  if [ -d "$DIR_TMP/ngx_devel_kit-0.2.19" ]; then
    rm -rf "$DIR_TMP/ngx_devel_kit-0.2.19"
  fi
}

wpcompfix() {
  # for wordpress auto installs via centmin.sh menu option 22, the wpsecure include
  # file needs an added deny all location context to prevent compressed files in
  # wordpress plugins that save to wp-content subdirectory from public access
  if [ -d /usr/local/nginx/conf ]; then
    WPSECUREDIRS=$(find /usr/local/nginx/conf/ -type f -name "wpsecure_*.conf")
    if [[ "$WPSECUREDIRS" ]]; then
      for wsf in ${WPSECUREDIRS[@]}; do
        if [[ -z "$(grep 'zip|gz|tar|bzip2|7z|txt' $wsf)" ]]; then
          echo "location ~* /(wp-content)/(.*?)\.(zip|gz|tar|bzip2|7z|txt)\$ { deny all; }" >> "$wsf";
        fi
      done
    fi
  fi
}

# Update only recognized WordPress defaults. Recognition stages candidates without
# executing WordPress or sourcing an installed configuration as shell code.
wp_config_update() (
  local conf=/usr/local/nginx/conf work='' backup='' committed=n reload_attempted=n
  local logdir=${CENTMINLOGDIR:-/root/centminlogs} logfile
  local file number replacement required i
  local -a changed_files=() changed_numbers=()
  [[ -d "$conf/wpincludes" && ! -L "$conf" && ! -L "$conf/wpincludes" ]] || return 0
  umask 077
  if ! mkdir -p "$logdir" 2>/dev/null || ! logfile=$(mktemp --suffix=_wordpress_config_update.log "$logdir/centminmod_${SCRIPT_VERSION:-unknown}_$(date +%d%m%y-%H%M%S)_XXXXXXXX" 2>/dev/null); then
    echo "WordPress configuration update skipped: cannot create log in $logdir."
    return 1
  fi
  # Keep complete diagnostics in the log; only explicit notices reach the menu.
  exec 3>&1 >>"$logfile" 2>&1 || return 1
  _wp_notice() {
    printf '%s\n' "$*"
    printf '%s\n' "$*" >&3
  }
  _wp_nginx_running() {
    if [[ -d /run/systemd/system ]]; then
      systemctl is-active --quiet nginx
    else
      pgrep -x nginx >/dev/null 2>&1
    fi
  }
  _wp_restore() {
    local failed=n
    for ((i=0; i<${#changed_files[@]}; i++)); do
      file=${changed_files[i]}
      number=${changed_numbers[i]}
      replacement=$(mktemp "${file}.wp-restore.XXXXXXXX") || { failed=y; continue; }
      if cp -a -- "$backup/$number.conf" "$replacement" && mv -f -- "$replacement" "$file"; then
        :
      else
        rm -f -- "$replacement"
        failed=y
      fi
    done
    if [[ ${#changed_files[@]} -gt 0 ]]; then
      echo "WordPress configuration rollback: originals saved in $backup"
      if [[ "$failed" = y ]]; then
        _wp_notice "ERROR: could not restore every file. Restore the remaining originals using $backup/manifest."
      elif [[ "$reload_attempted" = y ]] && ! cmservice_disabled nginx && _wp_nginx_running; then
        if ! command nginx -t || ! cmservice_if_enabled nginx reload; then
          _wp_notice 'ERROR: originals restored, but nginx could not reload them.'
        fi
      fi
    fi
  }
  _wp_cleanup() {
    trap '' HUP INT TERM
    local status=$1
    # A signal can arrive after creating a replacement but before its rename.
    [[ -z "${replacement:-}" ]] || rm -f -- "$replacement"
    [[ "$committed" = y ]] || _wp_restore
    [[ -z "$work" ]] || rm -rf -- "$work"
    printf 'Finished WordPress configuration check: %s; status=%s; committed=%s\n' "$(date -u +%FT%TZ)" "$status" "$committed"
    if [[ "$status" -ne 0 ]]; then
      _wp_notice "WordPress configuration update failed. Log: $logfile"
    fi
    return "$status"
  }
  trap '_wp_cleanup $?' EXIT
  trap 'echo "Interrupted WordPress configuration update"; exit 1' HUP INT TERM
  printf 'Starting WordPress configuration check: %s; version=%s; source=%s\n' "$(date -u +%FT%TZ)" "${SCRIPT_VERSION:-unknown}" "$SCRIPT_DIR"
  for required in nginx perl flock; do
    command -v "$required" >/dev/null 2>&1 || { echo "Skipped: missing command $required."; return 0; }
  done
  if cmservice_disabled nginx || ! _wp_nginx_running; then
    echo 'Skipped: nginx is disabled or stopped.'
    return 0
  fi
  [[ ! -L /var/lock/centminmod-wp-config.lock ]] || { echo 'Skipped: update lock is symlinked.'; return 0; }
  exec 9>/var/lock/centminmod-wp-config.lock || return 1
  flock -n 9 || { echo 'Skipped: another WordPress configuration update holds the lock.'; return 0; }
  work=$(mktemp -d /var/tmp/centminmod-wp.XXXXXXXX) || return 1
  if ! command nginx -T >"$work/nginx.dump"; then
    _wp_notice "WordPress configuration update skipped: existing nginx configuration does not validate. Log: $logfile"
    return 0
  fi
  # Log per-file skip reasons even when terminal verbosity is disabled.
  # PHP_SLOT_BRANCHES (inc/php_slot.inc): sites switched to a PHP-FPM slot are recognised too
  perl - "$SCRIPT_DIR" "$conf" "$work" "${WP_CONFIG_UPDATE_VERBOSE:-n}" "${PHP_SLOT_BRANCHES:-}" <<'CM_WORDPRESS_CONFIG' || return 1
use strict;
use warnings;
use Cwd qw(abs_path);
use File::Basename qw(basename);
use File::Temp qw(tempfile);
my ($repo, $conf, $work, $verbose, $slot_branches) = @ARGV;
open my $console, '>&', 3 or die "cannot open console descriptor\n";
die "invalid paths\n" unless defined $work && -d $repo && -d $conf && -d $work;
my (%active, %parents, %staged, %safe_cache);
my $count = 0;
my $manifest;
my $ambiguous_includes = 0;
sub readfile { my ($p) = @_; open my $fh, '<', $p or return; local $/; return <$fh>; }
sub plain_file {
    my ($p) = @_;
    return 0 unless $p =~ m{^/[A-Za-z0-9_./-]+$} && $p !~ m{(?:^|/)\.\.(?:/|$)};
    my @st = lstat $p;
    return @st && -f _ && !-l _ && $st[3] == 1 && (abs_path($p) // '') eq $p;
}
sub norm { my $s = shift // ''; return join "\n", grep { length && !/^#/ } map { my $line = $_; $line =~ s/^\s+|\s+$//g; $line } split /\n/, $s; }
sub note {
    print "WordPress compatibility: $_[0]\n";
    print {$console} "WordPress compatibility: $_[0]\n" if $verbose =~ /^[yY]$/;
}
sub includes {
    my $s = shift;
    my (@paths, @directive);
    # Read tokens so comments and quoted argument text are not directives.
    while ($s =~ /\G(?:\s+|\#[^\n]*|("(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|[{};]|(?:\\.|\$\{[A-Za-z0-9_]+\}|[^\s{};"'\\])+))/gc) {
        my $token = $1;
        next unless defined $token;
        if ($token =~ /^[{};]$/) {
            if (@directive && $directive[0] =~ /^(?:include|"include"|'include')$/) {
                if ($token ne ';' || @directive != 2) { $ambiguous_includes = 1; }
                else {
                    my $path = $directive[1];
                    $path =~ s/^(?:"([^"]*)"|'([^']*)')$/defined $1 ? $1 : $2/e;
                    if ($path !~ m{^[A-Za-z0-9_./*?-]+$}) { $ambiguous_includes = 1; }
                    else { push @paths, $path; }
                }
            }
            @directive = ();
        } else { push @directive, $token; }
    }
    $ambiguous_includes = 1 if (pos($s) // 0) != length($s) || @directive;
    return @paths;
}
sub live {
    my ($p) = @_;
    return unless exists $active{$p} && plain_file($p);
    my $s = readfile($p);
    return unless defined $s && norm($s) eq norm($active{$p});
    return $s;
}
sub stage {
    my ($p, $new) = @_;
    return if exists $staged{$p};
    my $old = live($p); return unless defined $old;
    return if $old eq $new;
    ++$count;
    for my $item ([old => $old], [new => $new]) {
        open my $fh, '>', "$work/$item->[0].$count" or die "cannot stage config\n";
        print {$fh} $item->[1]; close $fh or die "cannot close staged config\n";
    }
    $staged{$p} = $new;
    print {$manifest} "$p\t$count\n";
}
my $dump = readfile("$work/nginx.dump") // die "missing nginx dump\n";
while ($dump =~ /^# configuration file ([^\n]+):\n(.*?)(?=^# configuration file |\z)/msg) {
    $active{$1} = $2;
}
for my $p (keys %active) {
    for my $child (includes($active{$p})) {
        $child = "$conf/$child" unless $child =~ m{^/};
        if ($child =~ /[*?\[]/) {
            if ($child =~ m{(?:^|/)\.\.?(?:/|$)|//}) { $ambiguous_includes = 1; next; }
            # Match only files which nginx actually opened, without traversing disk.
            my $pattern = quotemeta($child); $pattern =~ s{\\\*}{[^/]*}g; $pattern =~ s{\\\?}{[^/]}g;
            for my $q (grep { /^$pattern$/ } keys %active) { my $target = abs_path($q) // $q; $parents{$target}{$p} = 1; }
        } else { my $target = abs_path($child) // $child; $parents{$target}{$p} = 1; }
    }
}
open $manifest, '>', "$work/changes" or die "cannot create manifest\n";
my @sources = qw(inc/wpsetup.inc tools/regen_wpsecure.sh tools/wp-cache-enabler-generate.sh);
my %source = map { $_ => readfile("$repo/$_") // '' } @sources;
sub heredoc {
    my ($file, $target, $delimiter) = @_;
    my $s = $source{$file};
    while ($s =~ /^\s*cat\s+>[^\n]*\Q$target\E[^\n]*<<\s*\Q$delimiter\E\s*\n(.*?)^\Q$delimiter\E\s*$/msg) { return $1; }
    return '';
}
sub render {
    my ($s, $vars) = @_;
    $s =~ s/(?<!\\)\$(?:\{([A-Za-z_]\w*)\}|([A-Za-z_]\w*))/exists $vars->{defined $1 ? $1 : $2} ? $vars->{defined $1 ? $1 : $2} : ''/ge;
    $s =~ s/\\([\$`\\])/$1/g;
    $s =~ s{\Q/usr/local/nginx/conf\E}{$conf}g;
    return $s;
}
sub variants {
    my ($s) = @_;
    my $no_geo = $s; $no_geo =~ s/^\s*fastcgi_param GEOIP_[^\n]*\n//mg;
    # also match sites made before the template commented out fastcgi_keep_conn
    my @base = ($s, $no_geo);
    return (@base, map { (my $k = $_) =~ s/^([ \t]*)#(fastcgi_keep_conn[ \t]+on;[ \t]*)$/$1$2/mg; $k } @base);
}
sub matches { my ($s, @templates) = @_; return scalar grep { defined $_ && length($_) && norm($s) eq norm($_) } @templates; }
sub strip_oauth { my $s = shift; $s =~ s/^# WordPress OAuth discovery start\n.*?^# WordPress OAuth discovery end\n?//msg; return $s; }
# a standard WordPress subdirectory path: menu 22 takes any name, so path parts may hold dots (/release.v2), never a . or .. part
my $wp_prefix_re = qr{^(?:/(?!\.\.?(?:/|$))[A-Za-z0-9_.-]+)*$};
# PHP-FPM slots (inc/php_slot.inc): phpslot switch points a site's php.conf, php-wpsc.conf and
# php-rediscache.conf includes at phpXY.conf, phpXY-wpsc.conf and phpXY-rediscache.conf, and a
# FastCGI cache site's fastcgi_pass at 127.0.0.1:90XY. Templates are matched with the primary
# PHP's names put back; staged files keep the live text, so a site stays on its slot
my $slot_alt = join '|', grep { /^[0-9]{2}$/ } split ' ', ($slot_branches // '');
sub unslot {
    my $s = shift // '';
    $s =~ s{(include[ \t]+\Q$conf\E/php)(?:$slot_alt)((?:-wpsc|-rediscache)?\.conf[ \t]*;)}{$1$2}g if length $slot_alt;
    return $s;
}
my $map_path = "$conf/wpfastcgi_cache_map.conf";
my $map_new = render(heredoc('inc/wpsetup.inc', 'wpfastcgi_cache_map.conf', 'FCD'), {});
my $map_old = $map_new;
$map_old =~ s/^\s*~\^\/\(\?:\[\^\/\?\]\+\/\)\*wp-json[^\n]*$/    ~^\/wp-json                       1;/m;
$map_old =~ s/^\s*~\^\/\(\?:\[\^\/\?\]\+\/\)\*\[\.\]well-known[^\n]*\n//m;
# maps made before the tracking map matched whole queries; update_wp_query_maps replaces that map
sub old_ignorearg {
    my $s = shift;
    $s =~ s/^map \$args \$wpfcgi_ignorearg \{\n.*?^\}\n/map \$args \$wpfcgi_ignorearg {\n    default             0;\n    ~*fbclid            1;\n    ~*gclid             1;\n    ~*utm               1;\n}\n/ms;
    return $s;
}
my @map_old = ($map_old, old_ignorearg($map_old));
my @map_new = ($map_new, old_ignorearg($map_new));
my $map_live = live($map_path);
if (defined $map_live) {
    my $empty_includes = 1;
    for my $p (includes($map_new)) { my $s = live($p); $empty_includes = 0 if !defined $s || length norm($s); }
    if ($empty_includes && matches($map_live, @map_old, @map_new)) {
        $safe_cache{$map_path} = 1;
        if (matches($map_live, @map_old)) {
            my @rules = grep { /wp-json|well-known\/oauth-/ } split /\n/, $map_new;
            my $new = $map_live;
            my $n = $new =~ s/^\s*~\^\/wp-json\s+1;\s*$/join("\n", @rules)/me;
            stage($map_path, $new) if $n == 1;
        }
    } else { note("skip $map_path: customized map or map include"); }
}
my $php_template = heredoc('inc/wpsetup.inc', '/php-fastcgicache.conf', 'HFF');
for my $p (sort keys %active) {
    next unless $p =~ m{^\Q$conf\E/wpincludes/([a-zA-Z0-9.-]+)/php-fastcgicache\.conf$};
    my $s = live($p); next unless defined $s;
    my $stock_pass = $s;
    $stock_pass =~ s/^([ \t]*fastcgi_pass[ \t]+)127\.0\.0\.1:90(?:$slot_alt)([ \t]*;)/${1}wpfcgi_cache_php$2/m if length $slot_alt;
    my ($zone) = $s =~ /^\s*fastcgi_cache\s+([A-Za-z0-9_]+);\s*$/m;
    next unless defined $zone;
    my $new = render($php_template, { fastcgicache_name => $zone });
    my $old = $new; $old =~ s/ \$http_authorization(?=;)//g;
    # also match sites made before the template stopped ignoring Set-Cookie
    my @stock = ($new, $old);
    push @stock, map { (my $k = $_) =~ s/^([ \t]*fastcgi_ignore_headers[ \t]+Cache-Control[ \t]+Expires);/$1 Set-Cookie;/m; $k } ($new, $old);
    if ($safe_cache{$map_path} && matches($stock_pass, map { variants($_) } @stock)) {
        $safe_cache{$p} = 1;
        my $changed = $s;
        $changed =~ s/^(\s*fastcgi_(?:no_cache|cache_bypass)\s+[^;\n]*)(;)/$1 . (index($1, '$http_authorization') >= 0 ? '' : ' $http_authorization') . $2/gme;
        # never cache a response that sets a cookie: it would be replayed to other visitors
        $changed =~ s/^([ \t]*fastcgi_ignore_headers[ \t]+Cache-Control[ \t]+Expires)[ \t]+Set-Cookie;/$1;/m;
        stage($p, $changed);
    } else { note("skip $p: customized FastCGI configuration or shared map"); }
}
my $redis_template = heredoc('inc/wpsetup.inc', '/rediscache_', 'XFF');
my ($redis_rule) = $redis_template =~ /(# Bypass stored and new OAuth discovery responses[^\n]*\nif .*?\n}\n)/s;
$redis_rule = render($redis_rule // '', {});
for my $p (sort keys %active) {
    next unless $p =~ m{^\Q$conf\E/wpincludes/([a-zA-Z0-9.-]+)/rediscache_\1\.conf$};
    my $s = live($p); next unless defined $s;
    my ($prefix) = $s =~ /^\s*location ~\* (.*?)\/wp-content\/uploads\/nginx-helper\//m;
    next unless defined $prefix && $prefix =~ $wp_prefix_re;
    my $new = render($redis_template, { WPSUBDIR => $prefix });
    my $old = $new; $old =~ s/\Q$redis_rule\E//;
    for my $t ($new, $old) { $t =~ s/^if \(\$redis_device = mobile\) \{ set \$skip_cache 1; \}\n//m unless $s =~ /^\s*if \(\$redis_device = mobile\)/m; }
    # sites made before the 21600 TTL fix: Redis EXPIRE rejected 6h, so pages were stored without a TTL
    my ($new_6h, $old_6h) = map { (my $t = $_) =~ s/^(\s*redis2_query expire \$key) 21600;/$1 6h;/m; $t } ($new, $old);
    if (matches($s, $old, $new, $old_6h, $new_6h)) {
        $safe_cache{$p} = 1;
        my $changed = $s;
        my $ok = 1;
        if (matches($s, $old, $old_6h)) {
            my $n = $changed =~ s/^(?=\s*if \(\$request_uri ~\*)/$redis_rule\n/m;
            $ok = $n == 1;
        }
        $changed =~ s/^(\s*redis2_query expire \$key) 6h;/$1 21600;/m;
        stage($p, $changed) if $ok;
    } else { note("skip $p: customized Redis configuration"); }
}
sub mysql_read {
    my ($client, $defaults_path, $sql) = @_;
    my $pid = open(my $pipe, '-|'); return unless defined $pid;
    if (!$pid) {
        open STDERR, '>', '/dev/null';
        exec $client, "--defaults-file=$defaults_path", '--connect-timeout=3', '--batch', '--raw', '--skip-column-names', '--execute', $sql;
        exit 1;
    }
    my ($out, $ok);
    eval {
        local $SIG{ALRM} = sub { die "database timeout\n" };
        alarm 10; $out = '';
        while (1) {
            my $chunk; my $bytes = read $pipe, $chunk, 8193 - length($out);
            die "database read failed\n" unless defined $bytes;
            last unless $bytes;
            $out .= $chunk;
            die "oversized database response\n" if length($out) > 8192;
        }
        $ok = close $pipe; alarm 0;
    };
    if ($@) { alarm 0; kill 9, $pid; close $pipe; waitpid $pid, 0; return; }
    return $ok ? $out : undef;
}
sub site_urls {
    my ($domain, $prefix) = @_;
    my $p = "/home/nginx/domains/$domain/public$prefix/wp-config.php";
    return 0 unless plain_file($p);
    my $s = readfile($p); return 0 unless defined $s && length($s) < 131072;
    # Keep strings intact while removing comments. Never execute site PHP.
    $s =~ s{('(?:\\.|[^'\\])*'|"(?:\\.|[^"\\])*"|/\*.*?\*/|//[^\n]*|\#[^\n]*)}{substr($1,0,1) eq q{'} || substr($1,0,1) eq q{"} ? $1 : ''}gse;
    my %literal;
    while ($s =~ /^\s*define\s*\(\s*(['"])([A-Z_]+)\1\s*,\s*(['"])([^'"\r\n\\]*)\3\s*\)\s*;\s*$/mg) {
        return 0 if exists $literal{$2};
        $literal{$2} = $4;
    }
    return 0 if $s =~ /\b(?:MULTISITE|SUBDOMAIN_INSTALL|DOMAIN_CURRENT_SITE|PATH_CURRENT_SITE)\b/;
    for my $key (qw(DB_NAME DB_HOST DB_USER DB_PASSWORD WP_HOME WP_SITEURL)) {
        my $occurrences = () = $s =~ /\b\Q$key\E\b/g;
        return 0 if $occurrences && ($occurrences != 1 || !exists $literal{$key});
    }
    return 0 unless ($literal{DB_NAME} // '') =~ /^[A-Za-z0-9_]+$/ &&
        ($literal{DB_HOST} // '') =~ /^(?:localhost|127\.0\.0\.1)(?::3306)?$/;
    return 0 unless ($literal{DB_USER} // '') =~ /^wpdb[0-9]+u[0-9]+$/ &&
        ($literal{DB_PASSWORD} // '') =~ /^[A-Za-z0-9]+$/;
    my @prefixes = $s =~ /^\s*\$table_prefix\s*=\s*['"]([A-Za-z0-9_]+)['"]\s*;\s*$/mg;
    return 0 unless @prefixes == 1;
    # Extra PHP execution can redefine constants or select another database.
    # Permit literal settings and the stock WordPress bootstrap only.
    my $code = $s;
    $code =~ s/<\?php|\?>//g;
    $code =~ s/^\s*define\s*\(\s*(['"])[A-Z_]+\1\s*,\s*(?:'(?:\\.|[^'\\])*'|"(?:\\.|[^"\\\$])*"|true|false|[0-9]+)\s*\)\s*;\s*$//mg;
    $code =~ s/^\s*\$table_prefix\s*=\s*['"][A-Za-z0-9_]+['"]\s*;\s*$//mg;
    $code =~ s/if\s*\(\s*!\s*defined\s*\(\s*['"]ABSPATH['"]\s*\)\s*\)\s*\{\s*define\s*\(\s*['"]ABSPATH['"]\s*,\s*(?:__DIR__|dirname\(\s*__FILE__\s*\))\s*\.\s*['"]\/['"]\s*\)\s*;\s*\}//s;
    $code =~ s/require_once\s*\(?\s*ABSPATH\s*\.\s*['"]wp-settings\.php['"]\s*\)?\s*;//s;
    return 0 if $code =~ /\S/;
    my $client;
    for my $name (qw(mariadb mysql)) {
        for my $dir (split /:/, $ENV{PATH} // '') {
            if ($dir =~ m{^/} && -f "$dir/$name" && -x _) { $client = "$dir/$name"; last; }
        }
        last if defined $client;
    }
    return 0 unless defined $client;
    # Use the site's generated account, never the administrator's client defaults.
    # A custom account/password requires manual verification instead.
    my ($defaults, $defaults_path) = tempfile('wp-mysql-XXXXXX', DIR => $work, UNLINK => 1);
    my $db_host = $literal{DB_HOST}; $db_host =~ s/:3306$//;
    my $protocol = $db_host eq 'localhost' ? 'socket' : 'tcp';
    print {$defaults} "[client]\nuser=$literal{DB_USER}\npassword=$literal{DB_PASSWORD}\nhost=$db_host\nprotocol=$protocol\nport=3306\n";
    close $defaults or return 0;
    my $table = "$prefixes[0]options";
    my $metadata = "SELECT TABLE_TYPE,ENGINE FROM information_schema.TABLES WHERE TABLE_SCHEMA='$literal{DB_NAME}' AND TABLE_NAME='$table'; SELECT COUNT(*) FROM information_schema.COLUMNS WHERE TABLE_SCHEMA='$literal{DB_NAME}' AND TABLE_NAME='$table' AND EXTRA LIKE '%GENERATED%'";
    my $metadata_out = mysql_read($client, $defaults_path, $metadata);
    if (!defined $metadata_out || $metadata_out !~ /\ABASE TABLE\t(?:InnoDB|MyISAM)\n0\n?\z/i) { unlink $defaults_path; return 0; }
    my $sql = "START TRANSACTION READ ONLY; SELECT option_name,option_value FROM `$literal{DB_NAME}`.`$table` WHERE option_name IN ('home','siteurl'); COMMIT";
    my $out = mysql_read($client, $defaults_path, $sql);
    unlink $defaults_path;
    my $ok = defined $out;
    return 0 unless $ok && defined $out && length($out) < 8192;
    my %urls;
    for my $line (split /\n/, $out) {
        my ($key, $value) = split /\t/, $line, 2;
        return 0 unless defined $value && $key =~ /^(?:home|siteurl)$/ && !exists $urls{$key};
        $urls{$key} = $value;
    }
    $urls{home} = $literal{WP_HOME} if exists $literal{WP_HOME};
    $urls{siteurl} = $literal{WP_SITEURL} if exists $literal{WP_SITEURL};
    for my $key (qw(home siteurl)) {
        return 0 unless ($urls{$key} // '') =~ m{^https?://(?:www\.)?\Q$domain$prefix\E/?$};
    }
    return 1;
}
sub vhost_norm {
    my $s = norm(shift);
    $s =~ s/^(?:listen|server_name|access_log|error_log|http2|http2_[a-z_]+|spdy_headers_comp|ssl_(?:dhparam|certificate|certificate_key|ciphers|prefer_server_ciphers|buffer_size|session_tickets|stapling|stapling_verify|trusted_certificate))\s+[^;{}\n]*;\s*$//mg;
    # acmetool enables these stock resolver directives for live certificates.
    $s =~ s/^(?:resolver 8\.8\.8\.8 8\.8\.4\.4 1\.1\.1\.1 1\.0\.0\.1 valid=10m;|resolver_timeout 10s;)[ \t]*$//mg;
    return norm($s);
}
sub vhost_match {
    my ($s, $vars) = @_;
    $s = unslot($s);
    # acmetool moves only certificate directives to this validated TLS include.
    $s =~ s{^\s*include \Q$conf/ssl/$vars->{vhostname}/$vars->{vhostname}.crt.key.conf\E;[ \t]*$}{}mg;
    my $actual = vhost_norm($s);
    my $redirect = "server {\nreturn 302 https://$vars->{vhostname}\$request_uri;\nroot /home/nginx/domains/$vars->{vhostname}/public;\ninclude $conf/staticfiles.conf;\n}";
    $actual =~ s/^\Q$redirect\E\n//;
    for my $file ($sources[0]) {
        for my $delimiter (qw(ENSS ESS END)) {
            my $body = heredoc($file, 'conf.d/', $delimiter); next unless length $body;
            for my $cache (qw(supercache enabler redis fastcgi)) {
                my $t = render($body, $vars);
                if ($cache ne 'supercache') {
                    $t =~ s/^(\s*)include ([^\n]*\/wpsupercache_[^\n]*;)/$1#$2/m;
                    $t =~ s/^(\s*)(try_files \/wp-content\/cache\/supercache\/[^\n]*)/$1#$2/m;
                    my $name = $cache eq 'enabler' ? 'wpcacheenabler' : $cache eq 'redis' ? 'rediscache' : 'wpfastcgicache_include';
                    $t =~ s/^(\s*)#(include [^\n]*\/\Q$name\E_[^\n]*;)/$1$2/m;
                    if ($cache eq 'enabler') { $t =~ s/^(\s*)#(try_files \$cache_enabler_uri_webp[^\n]*)/$1$2/m; }
                    else {
                        $t =~ s/^(\s*)#(try_files \$uri \$uri\/ \Q$vars->{WPSUBDIR}\E\/index\.php\?\$args;)/$1$2/m;
                        my $php = $cache eq 'redis' ? "$conf/php-rediscache.conf" : "$conf/wpincludes/$vars->{vhostname}/php-fastcgicache.conf";
                        if ($cache eq 'redis') {
                            $t =~ s{^([ \t]*)(include \Q$conf/php-wpsc.conf\E;)}{$1#$2}mg;
                            $t =~ s{^([ \t]*)#(include \Q$conf/php-rediscache.conf\E;)}{$1$2}mg;
                        } else {
                            $t =~ s{\Q$conf/php-wpsc.conf\E}{$php}g;
                        }
                    }
                }
                my @t = ($t);
                # Cache Enabler sites made since 141.00beta01 turn off open_file_cache in location /
                if ($cache eq 'enabler') { (my $o = $t) =~ s/^(\s*)#(open_file_cache off;)/$1$2/m; push @t, $o; }
                for my $u (@t) {
                    for my $login (0,1) {
                        my $candidate = $u;
                        $candidate =~ s/^\s*auth_basic(?:_user_file)?[^\n]*\n//mg unless $login;
                        return 1 if $actual eq vhost_norm($candidate);
                    }
                }
            }
        }
    }
    return 0;
}
sub dependency_ok {
    my ($p, $vars, $seen) = @_;
    return 1 if $seen->{$p}++;
    my $s = live($p); return 0 unless defined $s;
    return 0 unless $p =~ m{^\Q$conf\E/(?:[A-Za-z0-9_.-]+/)*[A-Za-z0-9_.-]+$};
    # the includes are checked as they are, the text as if the site were on the primary PHP
    my @children = includes($s);
    $s = unslot($s);
    # a phpslot copy of php.conf, php-wpsc.conf or php-rediscache.conf (php_slot_clone): its
    # marker line, then that file's text with its fastcgi_pass on the slot port. It is checked
    # as that file, with the stock 127.0.0.1:9000 backend put back
    if (length $slot_alt && $p =~ m{^\Q$conf\E/php($slot_alt)((?:-wpsc|-rediscache)?)\.conf$}) {
        my ($xy, $from) = ($1, "$conf/php$2.conf");
        return 0 unless $s =~ s{\A# generated by centmin-cli\.sh phpslot from \Q$from\E: PHP slot backend 127\.0\.0\.1:90$xy\n}{}
            && $s =~ s/^([ \t]*fastcgi_pass[ \t]+)127\.0\.0\.1:90$xy([ \t]*;)/${1}127.0.0.1:9000$2/m;
        $p = $from;
    }
    my $base = basename($p);
    my $ok = 0;
    if ($p eq $vars->{wpsecure}) { $ok = 1; }
    elsif ($p eq "$conf/autoprotect/$vars->{vhostname}/autoprotect-$vars->{vhostname}.conf" || $p eq "$conf/pre-staticfiles-local-$vars->{vhostname}.conf" || $p eq "$conf/pre-staticfiles-global.conf") { $ok = !length norm($s); }
    elsif ($p eq "$conf/ssl_include.conf" || $p eq "$conf/ssl/$vars->{vhostname}/$vars->{vhostname}.crt.key.conf") {
        $ok = norm($s) !~ /^(?!ssl_[a-z_]+\s+[^;{}\n]+;$).+/m;
    }
    elsif ($p eq "$conf/jetpack_whitelist_ip.conf") {
        $ok = norm($s) =~ /(?:^|\n)deny all;$/ && norm($s) !~ /^(?!(?:allow [0-9a-fA-F.:\/]+;|deny all;)$).+/m;
    }
    elsif ($safe_cache{$p}) { $ok = 1; }
    elsif ($p =~ m{^\Q$conf\E/(?:php(?:-wpsc)?|staticfiles|drop|503include-main|503include-only|vts_server)\.conf$}) {
        my $name = $base eq 'php-wpsc.conf' ? 'php.conf' : $base;
        my $stock = readfile("$repo/config/nginx/$name");
        if (defined $stock) {
            $stock =~ s{\Q/usr/local/nginx/conf\E}{$conf}g;
            my $host = $stock; $host =~ s/fastcgi_param  SERVER_NAME        \$server_name;/fastcgi_param  SERVER_NAME        \$http_host;/;
            my $candidate = $s;
            $candidate =~ s/^[ \t]*fastcgi_pass[ \t]+127\.0\.0\.1:9000;[ \t]*$/fastcgi_pass dft_php;/mg if $name eq 'php.conf';
            $ok = matches($candidate, variants($stock), variants($host)) || ($base eq 'vts_server.conf' && !length norm($s));
            if ($ok && $s =~ /^\s*fastcgi_pass\s+dft_php;\s*$/m) {
                my $upstream = live("$conf/default_phpupstream.conf");
                $ok = defined $upstream && matches($upstream, map {
                    "upstream dft_php {\nzone dftphp_zone $_;\nserver 127.0.0.1:9000;\nkeepalive 2;\n}"
                } qw(128k 256k));
            }
        }
    }
    else {
        my %templates = (
            'php-rediscache.conf' => ['inc/wpsetup.inc', 'php-rediscache.conf', 'HFF'],
            "wpsupercache_$vars->{vhostname}.conf" => ['inc/wpsetup.inc', '/wpsupercache_', 'EFF'],
            "wpcacheenabler_$vars->{vhostname}.conf" => ['inc/wpsetup.inc', '/wpcacheenabler_', 'HFA'],
            "wpfastcgicache_include_$vars->{vhostname}.conf" => ['inc/wpsetup.inc', '/wpfastcgicache_include_', 'FCC']);
        my $expected_path = $base eq 'php-rediscache.conf' ? "$conf/$base" : "$conf/wpincludes/$vars->{vhostname}/$base";
        if ($p eq $expected_path && (my $spec = $templates{$base})) {
            my $stock = render(heredoc(@$spec), $vars);
            my @stock = ($stock);
            if ($base =~ /^wpcacheenabler_/) {
                # sites made before the query string checks moved above the mobile and POST checks
                my ($old, $moved) = ($stock, '');
                $moved .= $1 if $old =~ s/^([ \t]*if \(\$cmwpcache_device = mobile\)[^\n]*\n)//m;
                $moved .= $1 if $old =~ s/^([ \t]*if \(\$request_method = POST\) \{\n[^\n]*\n[ \t]*\}\n)//m;
                push @stock, $old if $old =~ s/^([ \t]*set \$cache_uri \$request_uri;\n)/$1$moved/m;
            }
            my @nomobile = map { (my $n = $_) =~ s/^\s*if \(\$cmwpcache_device = mobile\)[^\n]*\n//m;
                $n =~ s/^if \(\$wpfcgi_cache_mobile = 1\) \{ set \$no_wpfastcgicache 1; \}\n//m; $n } @stock;
            $ok = length($stock) && matches($s, map { variants($_) } @stock, @nomobile);
        }
    }
    return 0 unless $ok;
    for my $child (@children) {
        $child = "$conf/$child" unless $child =~ m{^/};
        return 0 unless dependency_ok($child, $vars, $seen);
    }
    return 1;
}
for my $p (sort keys %active) {
    next unless $p =~ m{^\Q$conf\E/wpincludes/([a-zA-Z0-9.-]+)/wpsecure_\1\.conf$};
    my $domain = $1; my $s = live($p);
    if (!defined $s) { note("skip $p: unsafe path or changed file"); next; }
    my ($prefix) = $s =~ /^\s*location ~ \^(.*?)\/wp-admin\/admin-ajax\.php\$/m;
    if (!defined $prefix) { ($prefix) = $s =~ /^\s*location ~\* (.*?)\/wp-content\/cache\/autoptimize\//m; }
    if (!defined $prefix || $prefix !~ $wp_prefix_re) { note("skip $p: cannot identify a standard WordPress path"); next; }
    my %vars = (vhostname => $domain, WPSUBDIR => $prefix, wpsubdir_value => ($prefix ? substr($prefix,1) : ''), wpsecure => $p,
        DEDI_LISTEN => 'listen 80;', NGX_LOGFORMAT => 'main', COMP_HEADER => '#spdy_headers_comp 5',
        NONSUBDIR_INCLUDE => $prefix ? '' : "include $p;", SUBDIR_INCLUDE => $prefix ? "include $p;" : '');
    my ($recognized, $block);
    my $base = unslot($s);
    my $tail = 'location ~* /(wp-content)/(.*?)\.(zip|gz|tar|bzip2|7z|txt)$ { deny all; }';
    my $without_tail = $base; $without_tail =~ s/(?:^|\n)[ \t]*\Q$tail\E[ \t]*\n?\s*\z//;
    for my $file (@sources) {
        my $new = render(heredoc($file, '/wpsecure_', 'EEF'), \%vars); next unless length $new;
        my ($expected) = $new =~ /(^# WordPress OAuth discovery start\n.*?^# WordPress OAuth discovery end\n?)/ms;
        next unless defined $expected;
        my $old = strip_oauth($new);
        if (matches($base, $old) || matches($without_tail, $old)) { $recognized = 1; $block = $expected; last; }
        my @blocks = $base =~ /(^# WordPress OAuth discovery start\n.*?^# WordPress OAuth discovery end\n?)/msg;
        my $without_oauth = strip_oauth($base);
        my $without_oauth_tail = $without_oauth; $without_oauth_tail =~ s/(?:^|\n)[ \t]*\Q$tail\E[ \t]*\n?\s*\z//;
        if (@blocks == 1 && matches($blocks[0], $expected) && (matches($without_oauth, $old) || matches($without_oauth_tail, $old))) { $recognized = 2; last; }
    }
    if (!$recognized) { note("skip $p: customized or partial discovery rules"); next; }
    next if $recognized == 2;
    if ($ambiguous_includes) { note("skip $p: unsupported active include syntax may hide another consumer"); next; }
    my @vhosts = keys %{ $parents{$p} // {} };
    my $routing_ok = @vhosts > 0;
    for my $vhost (@vhosts) {
        my $v = live($vhost);
        if (!defined $v || $vhost !~ m{^\Q$conf\E/conf\.d/[^/]+\.conf$}) { $routing_ok = 0; last; }
        my $prestatic = join "\n", grep { /^\s*include \Q$conf\E\/pre-staticfiles-/ } split /\n/, $v;
        $vars{PRESTATIC_INCLUDES} = $prestatic;
        my ($zone) = (live("$conf/wpincludes/$domain/php-fastcgicache.conf") // '') =~ /^\s*fastcgi_cache\s+([A-Za-z0-9_]+);/m;
        $vars{fastcgicache_name} = $zone // '';
        if (!vhost_match($v, \%vars)) { $routing_ok = 0; last; }
        for my $child (includes($v)) {
            $child = "$conf/$child" unless $child =~ m{^/};
            if (!dependency_ok($child, \%vars, {})) { $routing_ok = 0; last; }
        }
        last unless $routing_ok;
    }
    if (!$routing_ok) { note("skip $p: customized vhost, cache, or included routing configuration"); next; }
    if (!site_urls($domain, $prefix)) { note("skip $p: cannot verify matching WordPress home/siteurl without executing site PHP"); next; }
    stage($p, "$s\n$block");
}
close $manifest or die "cannot close manifest\n";
CM_WORDPRESS_CONFIG
  [[ -s "$work/changes" ]] || { echo 'No configuration changes required or eligible.'; return 0; }
  # Recheck all active dependencies, including files which will not be edited.
  if ! command nginx -T >"$work/recheck.dump" ||
     ! cmp -s -- "$work/nginx.dump" "$work/recheck.dump"; then
    echo 'WordPress configuration update aborted: active configuration changed during preparation.'
    return 1
  fi
  backup=$(mktemp -d "$logdir/wordpress-config-backup.XXXXXXXX") || return 1
  cp -- "$work/changes" "$backup/manifest" || return 1
  echo "WordPress configuration backups: $backup"
  # Preserve every original before replacing any file. The recognizer never
  # stages symlinks, hardlinks, customized files or inactive/sample includes.
  while IFS=$'\t' read -r file number; do
    if [[ -L "$file" ]] || ! cmp -s -- "$file" "$work/old.$number" || ! cp -a -- "$file" "$backup/$number.conf"; then
      echo "WordPress configuration update aborted: $file changed or could not be backed up."
      return 1
    fi
  done < "$work/changes"
  while IFS=$'\t' read -r file number; do
    if [[ -L "$file" ]] || ! cmp -s -- "$file" "$work/old.$number"; then
      echo "WordPress configuration update aborted: $file changed during preparation."
      return 1
    fi
    replacement=$(mktemp "${file}.wp-update.XXXXXXXX") || return 1
    if ! cp -a -- "$file" "$replacement" || ! cat "$work/new.$number" >"$replacement"; then
      rm -f -- "$replacement"
      return 1
    fi
    changed_files+=("$file")
    changed_numbers+=("$number")
    if ! mv -f -- "$replacement" "$file"; then
      rm -f -- "$replacement"
      return 1
    fi
    echo "Updated: $file"
  done < "$work/changes"
  if ! command nginx -t; then
    echo 'WordPress configuration update failed validation; restoring originals.'
    return 1
  fi
  if cmservice_disabled nginx || ! _wp_nginx_running; then
    echo 'WordPress configuration update aborted: nginx service state changed; restoring originals.'
    return 1
  fi
  reload_attempted=y
  if ! cmservice_if_enabled nginx reload; then
    echo 'WordPress configuration reload failed; restoring originals.'
    return 1
  fi
  committed=y
  _wp_notice "Updated WordPress configuration (${#changed_files[@]} files). Backups: $backup"
)
# End WordPress configuration update.

entropy_centosseven() {
if [ -f /usr/lib/systemd/system/haveged.service ] && [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
  if [[ ! -d /etc/systemd/system/haveged.service.d || ! -f /etc/systemd/system/haveged.service.d/haveged.conf ]]; then
    mkdir -p /etc/systemd/system/haveged.service.d
cat > "/etc/systemd/system/haveged.service.d/haveged.conf" <<EFF
[Service]
ExecStart=
ExecStart=/usr/sbin/haveged -w 4067 -v 1 --Foreground
EFF
    systemctl daemon-reload >/dev/null 2>&1
    systemctl restart haveged >/dev/null 2>&1
    # cat /etc/systemd/system/haveged.service.d/haveged.conf
  fi
fi
}

ovhkernelcheck() {
  if [[ "$INITIALINSTALL" = [yY] ]]; then
    # check for new installs only whether server is OVH based 
    # and whether a custom kernel is used with exception for
    # Intel Xeon D-15xx Broadwell-DE processors which need
    # OVH custom kernel for the newer Intel network NIC support
    # Intel Corporation Ethernet Connection X552/X557-AT 10GBASE-T
    # OVHASNCHECK=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} https://ipinfo.io/org | grep -o 'OVH' >/dev/null 2>&1; echo $?)
    # v3 is retired and returns an error; v4 reports .asn and .asOrganization
    OVHASNCHECK=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT OVH CHECK $SCRIPT_VERSION" https://geoip.centminmod.com/v4 | jq -r '"\(.asn) \(.asOrganization)"' 2>/dev/null | grep -o 'OVH' >/dev/null 2>&1; echo $?)
    OVHKERNEL_CHECK=$(uname -r | grep '\-grs' >/dev/null 2>&1; echo $?)
    BROADWELLDE_CHECK=$(grep 'Xeon(R) CPU D-15' /proc/cpuinfo >/dev/null 2>&1; echo $?)
    # more sure way to check for OVH custom kernel if /root/.ovhrc file exists
    # can check value of variable DISTRIBKERNEL=1 for distro kernel or 
    # DISTRIBKERNEL=0 for custom OVH kernel and let it override ASN check too
    if [ -f /root/.ovhrc ]; then
      OVHRC_CHECK=$(awk -F "\"" '/DISTRIBKERNEL/ {print $2}' /root/.ovhrc)
      # check for both ovh dedicated and ovh vps which has empty OVHRC_CHECK values
      # if /root/.ovhrc exists = ovh based
      # if DISTRIBKERNEL value = 1 = distro kernel and not empty
      # if OVHRC_CHECK is empty = ovh based non-dedicated/vps
      if [[ "$OVHRC_CHECK" = '1' ]]; then
        # ovh dedicated with distro kernel
        OVHASNCHECK='1'
        OVHKERNEL_CHECK='1'
      elif [[ "$OVHRC_CHECK" != '1' && -z "$OVHRC_CHECK" ]]; then
        # ovh vps
        OVHASNCHECK='1'
        OVHKERNEL_CHECK='1'
      elif [[ "$OVHRC_CHECK" != '1' && ! -z "$OVHRC_CHECK" ]]; then
        OVHASNCHECK='0'
        OVHKERNEL_CHECK='0'
      fi    
    fi
    if [[ "$OVHASNCHECK" = '0' && "$OVHKERNEL_CHECK" = '0' && "$BROADWELLDE_CHECK" != '0' ]]; then
      echo
      echo "Detected OVH based server with custom OVH Linux kernel"
      echo "It's best to use CentOS distro default Linux Kernels"
      echo "aborting script..."
      exit
    fi
  fi
}

tcpcheck_centos() {
  # lnstat -c -1 -f nf_conntrack
  TCPMEMTOTAL=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
  # mem usage ~ NF_CTMAX x 288 bytes
  # mem usage ~ NF_CTHASHSIZE x 8 bytes
  if [ "$TCPMEMTOTAL" -le '385000' ]; then
    NF_CTMAX='16384'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '385000' && "$TCPMEMTOTAL" -le '770000' ]]; then
    NF_CTMAX='65536'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '770000' && "$TCPMEMTOTAL" -le '1049000' ]]; then
    NF_CTMAX='131072'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '1049000' && "$TCPMEMTOTAL" -le '2098000' ]]; then
    NF_CTMAX='524288'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '2098000' && "$TCPMEMTOTAL" -le '3147000' ]]; then
    NF_CTMAX='524288'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '3147000' && "$TCPMEMTOTAL" -le '4196000' ]]; then
    NF_CTMAX='524288'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '4196000' && "$TCPMEMTOTAL" -le '8392000' ]]; then
    NF_CTMAX='524288'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '8392000' && "$TCPMEMTOTAL" -le '16784000' ]]; then
    NF_CTMAX='1048576'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '16784000' && "$TCPMEMTOTAL" -le '33568000' ]]; then
    NF_CTMAX='1048576'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '33568000' && "$TCPMEMTOTAL" -le '67136000' ]]; then
    NF_CTMAX='1048576'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '67136000' && "$TCPMEMTOTAL" -le '134272000' ]]; then
    NF_CTMAX='1875008'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [[ "$TCPMEMTOTAL" -gt '134272000' && "$TCPMEMTOTAL" -le '268544000' ]]; then
    NF_CTMAX='1875008'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  elif [ "$TCPMEMTOTAL" -gt '268544000' ]; then
    NF_CTMAX='1875008'
    NF_CTHASHSIZE=$(($(awk -F ": " '/cache size/ {print $2}' /proc/cpuinfo | sed -e 's| KB||' | uniq) *1024*6/10/8))
  fi

if [[ ! -f /proc/user_beancounters ]]; then
    # create /etc/sysctl.d/101-sysctl.conf if doesn't exist on centos 7
    if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [ ! -f /etc/sysctl.d/101-sysctl.conf ]; then
        if [ -d /etc/sysctl.d ]; then
            if [[ ! -z "$NF_CTHASHSIZE" && -f /sys/module/nf_conntrack/parameters/hashsize ]]; then
              echo "$NF_CTHASHSIZE" > /sys/module/nf_conntrack/parameters/hashsize
            fi
            if [[ ! -z "$NF_CTHASHSIZE" && "$(grep 'hashsize' /etc/rc.local >/dev/null 2>&1; echo $?)" != '0' ]]; then
                echo "echo $NF_CTHASHSIZE > /sys/module/nf_conntrack/parameters/hashsize" >> /etc/rc.local
            fi

            # centos 7
            touch /etc/sysctl.d/101-sysctl.conf
            if [[ "$(grep 'centminmod added' /etc/sysctl.d/101-sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
              # nf_conntrack_helper defaults to 0 from kernel 4.7 and is gone from 6.0,
              # so only EL7's 3.10 kernel needs it set. tcp_tw_recycle is not written:
              # it was removed in kernel 4.12 and was already 0 by default on EL7.
              NF_CTHELPER_SYSCTL=''
              if [[ "$CENTOS_SEVEN" = '7' ]]; then
                NF_CTHELPER_SYSCTL='net.netfilter.nf_conntrack_helper=0'
              fi
cat >> "/etc/sysctl.d/101-sysctl.conf" <<EOF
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
net.netfilter.nf_conntrack_max = $NF_CTMAX
net.netfilter.nf_conntrack_tcp_timeout_established = 28800
net.netfilter.nf_conntrack_generic_timeout = 60
net.ipv4.tcp_challenge_ack_limit = 999999999
net.ipv4.tcp_mtu_probing = 1
net.ipv4.tcp_base_mss = 1024
net.unix.max_dgram_qlen = 4096
net.ipv4.udp_mem = 3145728 4194304 6291456
net.ipv4.udp_rmem_min = 16384
net.ipv4.udp_wmem_min = 16384
EOF
        /sbin/sysctl --system >/dev/null 2>&1
            fi           
        fi
    else
        # centos 6 check for missing new tcp settings backported to existing installs
        if [[ "$(grep 'centminmod added' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" = '0' ]]; then
            if [[ ! -z "$NF_CTHASHSIZE" && -f /sys/module/nf_conntrack/parameters/hashsize ]]; then
              # raise hashsize for conntrack entries
              echo "$NF_CTHASHSIZE" > /sys/module/nf_conntrack/parameters/hashsize
              if [[ ! -z "$NF_CTHASHSIZE" && "$(grep 'hashsize' /etc/rc.local >/dev/null 2>&1; echo $?)" != '0' ]]; then
                echo "echo $NF_CTHASHSIZE > /sys/module/nf_conntrack/parameters/hashsize" >> /etc/rc.local
              fi
            fi
            if [[ "$(grep 'net.ipv4.tcp_slow_start_after_idle=0' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then  
              echo "net.ipv4.tcp_slow_start_after_idle=0" >> /etc/sysctl.conf
            fi
            if [[ "$(grep 'net.ipv4.tcp_limit_output_bytes=65536' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then 
              echo "net.ipv4.tcp_limit_output_bytes=65536" >> /etc/sysctl.conf
            fi
            if [[ "$(grep 'net.ipv4.tcp_rfc1337=1' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then  
              echo "net.ipv4.tcp_rfc1337=1" >> /etc/sysctl.conf
            fi
            if [[ "$(grep 'net.netfilter.nf_conntrack_helper=0' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then 
              echo "net.netfilter.nf_conntrack_helper=0" >> /etc/sysctl.conf
            fi
            if [[ "$(grep 'net.netfilter.nf_conntrack_max = 524288' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
              echo "net.netfilter.nf_conntrack_max = 524288" >> /etc/sysctl.conf
            fi
            if [[ "$(grep 'net.netfilter.nf_conntrack_tcp_timeout_established = 28800' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
              echo "net.netfilter.nf_conntrack_tcp_timeout_established = 28800" >> /etc/sysctl.conf
            fi
            if [[ "$(grep 'net.netfilter.nf_conntrack_generic_timeout = 60' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
              echo "net.netfilter.nf_conntrack_generic_timeout = 60" >> /etc/sysctl.conf
            fi
            if [[ "$(grep 'net.ipv4.tcp_mtu_probing = 1' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
              echo "net.ipv4.tcp_mtu_probing = 1" >> /etc/sysctl.conf
            fi
            if [[ "$(grep 'net.ipv4.tcp_base_mss = 1024' /etc/sysctl.conf >/dev/null 2>&1; echo $?)" != '0' ]]; then
              echo "net.ipv4.tcp_base_mss = 1024" >> /etc/sysctl.conf
            fi
            sysctl -p >/dev/null 2>&1
        fi
    fi
fi
if [[ ! -f /proc/user_beancounters ]]; then
  # fix for https://community.centminmod.com/posts/34527/
  # CVE-2016-5696
  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [ -f /etc/sysctl.d/101-sysctl.conf ]; then
    if [[ -z "$(grep 'tcp_challenge_ack_limit' /etc/sysctl.d/101-sysctl.conf)" ]]; then
      echo "net.ipv4.tcp_challenge_ack_limit = 999999999" >> /etc/sysctl.d/101-sysctl.conf
      /sbin/sysctl --system >/dev/null 2>&1
    fi
    # raise centos 7 default net.unix.max_dgram_qlen from 512 to 4096
    if [[ -z "$(grep 'net.unix.max_dgram_qlen' /etc/sysctl.d/101-sysctl.conf)" ]]; then
      echo "net.unix.max_dgram_qlen = 4096" >> /etc/sysctl.d/101-sysctl.conf
      /sbin/sysctl --system >/dev/null 2>&1
    fi
    # older installs wrote keys that EL8+ kernels lack (tcp_tw_recycle) or
    # already default to 0 (nf_conntrack_helper); drop them so sysctl stops
    # reporting errors
    if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && grep -qE '^net\.(ipv4\.tcp_tw_recycle|netfilter\.nf_conntrack_helper)[[:space:]]*=' /etc/sysctl.d/101-sysctl.conf; then
      sed -i -E '/^net\.(ipv4\.tcp_tw_recycle|netfilter\.nf_conntrack_helper)[[:space:]]*=/d' /etc/sysctl.d/101-sysctl.conf
    fi
  fi
  if [[ "$CENTOS_SIX" = '6' && -f /etc/sysctl.conf ]]; then
    if [[ -z "$(grep 'tcp_challenge_ack_limit' /etc/sysctl.conf)" ]]; then
      echo "net.ipv4.tcp_challenge_ack_limit = 999999999" >> /etc/sysctl.conf
      sysctl -p >/dev/null 2>&1
    fi
  fi
fi
if [[ ! -f /proc/user_beancounters ]]; then
  # https://blog.cloudflare.com/path-mtu-discovery-in-practice/
  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [ -f /etc/sysctl.d/101-sysctl.conf ]; then
    if [[ -z "$(grep 'net.ipv4.tcp_mtu_probing' /etc/sysctl.d/101-sysctl.conf)" ]]; then
      echo "net.ipv4.tcp_mtu_probing = 1" >> /etc/sysctl.d/101-sysctl.conf
      /sbin/sysctl --system >/dev/null 2>&1
    fi
  fi
  if [[ "$CENTOS_SIX" = '6' && -f /etc/sysctl.conf ]]; then
    if [[ -z "$(grep 'net.ipv4.tcp_mtu_probing' /etc/sysctl.conf)" ]]; then
      echo "net.ipv4.tcp_mtu_probing = 1" >> /etc/sysctl.conf
      sysctl -p >/dev/null 2>&1
    fi
  fi
fi
if [[ ! -f /proc/user_beancounters ]]; then
  # https://blog.cloudflare.com/path-mtu-discovery-in-practice/
  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [ -f /etc/sysctl.d/101-sysctl.conf ]; then
    if [[ -z "$(grep 'net.ipv4.tcp_base_mss' /etc/sysctl.d/101-sysctl.conf)" ]]; then
      echo "net.ipv4.tcp_base_mss = 1024" >> /etc/sysctl.d/101-sysctl.conf
      /sbin/sysctl --system >/dev/null 2>&1
    fi
  fi
  if [[ "$CENTOS_SIX" = '6' && -f /etc/sysctl.conf ]]; then
    if [[ -z "$(grep 'net.ipv4.tcp_base_mss' /etc/sysctl.conf)" ]]; then
      echo "net.ipv4.tcp_base_mss = 1024" >> /etc/sysctl.conf
      sysctl -p >/dev/null 2>&1
    fi
  fi
fi
if [[ ! -f /proc/user_beancounters ]]; then
  # fix for https://community.centminmod.com/posts/35910/
  if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [ -f /etc/sysctl.d/101-sysctl.conf ]; then
    if [[ "$(sysctl -a 2>&1 | awk '/net.ipv4.tcp_tw_recycle/ {print $3}')" = '1' ]]; then
      sed -i 's|net.ipv4.tcp_tw_recycle.*|net.ipv4.tcp_tw_recycle = 0|' /etc/sysctl.d/101-sysctl.conf
      if [ -f /etc/sysctl.conf ]; then
        sed -i 's|net.ipv4.tcp_tw_recycle.*|net.ipv4.tcp_tw_recycle = 0|' /etc/sysctl.conf
      fi
      /sbin/sysctl --system >/dev/null 2>&1
    fi
  fi
  if [[ "$CENTOS_SIX" = '6' && -f /etc/sysctl.conf ]]; then
    if [[ "$(sysctl -a 2>&1 | awk '/net.ipv4.tcp_tw_recycle/ {print $3}')" = '1' ]]; then
      sed -i 's|net.ipv4.tcp_tw_recycle.*|net.ipv4.tcp_tw_recycle = 0|' /etc/sysctl.conf
      sysctl -p >/dev/null 2>&1
    fi
  fi
fi
if [[ ! -f /proc/user_beancounters ]]; then
  # fix for https://community.centminmod.com/posts/35922/
  # EL7 only: on EL8/EL9/EL10 tcp_loopback_sysctl_update below sets 2 (loopback only)
  if [[ "$CENTOS_SEVEN" = '7' ]] && [ -f /etc/sysctl.d/101-sysctl.conf ]; then
    if [[ "$(sysctl -a 2>&1 | awk '/net.ipv4.tcp_tw_reuse/ {print $3}')" = '1' ]]; then
      sed -i 's|net.ipv4.tcp_tw_reuse.*|net.ipv4.tcp_tw_reuse = 0|' /etc/sysctl.d/101-sysctl.conf
      if [ -f /etc/sysctl.conf ]; then
        sed -i 's|net.ipv4.tcp_tw_reuse.*|net.ipv4.tcp_tw_reuse = 0|' /etc/sysctl.conf
      fi
      /sbin/sysctl --system >/dev/null 2>&1
    fi
  fi
  if [[ "$CENTOS_SIX" = '6' && -f /etc/sysctl.conf ]]; then
    if [[ "$(sysctl -a 2>&1 | awk '/net.ipv4.tcp_tw_reuse/ {print $3}')" = '1' ]]; then
      sed -i 's|net.ipv4.tcp_tw_reuse.*|net.ipv4.tcp_tw_reuse = 0|' /etc/sysctl.conf
      sysctl -p >/dev/null 2>&1
    fi
  fi
fi
tcp_loopback_sysctl_update
}

# Loopback TCP settings for busy PHP sites. Runs on every centmin.sh and
# centmin-cli.sh start (tcpcheck_centos), after the sysctl files are created.
# - net.ipv4.tcp_tw_reuse = 2 on EL8/EL9/EL10: TIME_WAIT reuse for loopback
#   connections only (the kernel default; RHEL 8's 4.18 kernel has it too).
#   Centmin Mod has written 0 since 2016 (a9dbaaef), when the only choice was
#   1, for all connections. With 0, PHP sites that open new TCP
#   connections to Redis or MariaDB on 127.0.0.1 for every request fill the
#   1024-65535 port range with TIME_WAIT sockets, and connect() then burns
#   kernel CPU searching for a free port. Only a 0 or 1 line is changed, and
#   only when the running kernel accepts 2. EL7 and EL6 keep 0 (both turn 1
#   into 0 above). TCP_TW_REUSE_LOOPBACK='n' in custom_config.inc leaves the
#   line as it is.
# - net.ipv4.ip_local_reserved_ports = 9000-9005: the default PHP-FPM pool and
#   the extra pool templates listen on 127.0.0.1:9000-9005, inside the
#   ephemeral range. Reserving them stops an outgoing connection from taking
#   one as its source port, which makes a PHP-FPM restart fail with EADDRINUSE.
#   Added only when no ip_local_reserved_ports setting is active yet (the
#   running value is empty and no uncommented line sets it), to
#   /etc/sysctl.d/101-sysctl.conf (EL7-EL10, created by Centmin Mod) or
#   /etc/sysctl.conf (EL6).
tcp_loopback_sysctl_update() {
  [[ -f /proc/user_beancounters ]] && return 0
  local f files=() changed=0
  local twre='^[[:space:]]*net\.ipv4\.tcp_tw_reuse[[:space:]]*=[[:space:]]*[01][[:space:]]*$'
  if [[ "$CENTOS_SIX" = '6' ]]; then
    [[ -f /etc/sysctl.conf ]] && files=(/etc/sysctl.conf)
  elif [[ -f /etc/sysctl.d/101-sysctl.conf ]]; then
    files=(/etc/sysctl.d/101-sysctl.conf)
    [[ -f /etc/sysctl.conf ]] && files+=(/etc/sysctl.conf)
  fi
  [[ "${#files[@]}" -gt 0 ]] || return 0
  if [[ "$TCP_TW_REUSE_LOOPBACK" != [nN] ]] \
    && [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] \
    && grep -qE "$twre" "${files[@]}" 2>/dev/null; then
    if sysctl -qw net.ipv4.tcp_tw_reuse=2 >/dev/null 2>&1; then
      for f in "${files[@]}"; do
        grep -qE "$twre" "$f" && sed -i -E "s/${twre}/net.ipv4.tcp_tw_reuse = 2/" "$f"
      done
      changed=1
    fi
  fi
  if [[ -f /proc/sys/net/ipv4/ip_local_reserved_ports && -z "$(cat /proc/sys/net/ipv4/ip_local_reserved_ports)" ]] \
    && ! grep -qE '^[[:space:]]*net\.ipv4\.ip_local_reserved_ports[[:space:]]*=' "${files[@]}" 2>/dev/null; then
    [[ -s "${files[0]}" && -n "$(tail -c1 "${files[0]}")" ]] && echo >> "${files[0]}"
    echo "net.ipv4.ip_local_reserved_ports = 9000-9005" >> "${files[0]}"
    changed=1
  fi
  if [[ "$changed" -eq 1 ]]; then
    if [[ "$CENTOS_SIX" = '6' ]]; then
      sysctl -p >/dev/null 2>&1
    else
      /sbin/sysctl --system >/dev/null 2>&1
    fi
  fi
  return 0
}

remi_tweaks() {
  if [ -f /etc/yum.repos.d/remi-safe.repo ]; then
    sed -i 's|enabled=1|enabled=0|' /etc/yum.repos.d/remi-safe.repo
  fi
}

imagick_fixes() {
  if [[ -f /etc/ImageMagick/policy.xml || -f /etc/ImageMagick-6/policy.xml ]]; then
    if [ -f "${SCRIPT_DIR}/tools/imagemagick-fix.sh" ]; then
      "${SCRIPT_DIR}/tools/imagemagick-fix.sh" >/dev/null 2>&1
    fi
  fi
}

apache_protect() {
  if [[ -z "$(crontab -l 2>&1 | grep '/usr/local/src/centminmod/tools/autoprotect.sh')" && -f "/usr/local/src/centminmod/tools/autoprotect.sh" ]]; then
      crontab -l > cronjoblist
      sed -i '/autoprotect.sh/d' cronjoblist
      echo "13 23 * * * /usr/local/src/centminmod/tools/autoprotect.sh >/dev/null 2>&1" >> cronjoblist
      crontab cronjoblist
      rm -rf cronjoblist
  elif [[ "$(crontab -l | grep -q '11 \*/23'; echo $?)" -eq '0' && -f "/usr/local/src/centminmod/tools/autoprotect.sh" ]]; then
      crontab -l > cronjoblist
      sed -i '/autoprotect.sh/d' cronjoblist
      echo "13 23 * * * /usr/local/src/centminmod/tools/autoprotect.sh >/dev/null 2>&1" >> cronjoblist
      crontab cronjoblist
      rm -rf cronjoblist 
  fi
}

centossix_crsetup() {
  # centos <=6.7 openssl fix https://community.centminmod.com/posts/31166/
  if [[ ! -f /etc/yum.repos.d/CentOS-CR.repo && "$CENTOS_SIX" = '6' && "$(awk '{ print $3 }' /etc/redhat-release | sed -e 's|\.||')" -lt '68' ]]; then
    time $YUMDNFBIN -y -q install centos-release-cr${DISABLEREPO_DNF}
    sed -i 's/enabled=1/enabled=0/g' /etc/yum.repos.d/CentOS-CR.repo
    echo "priority=1" >> /etc/yum.repos.d/CentOS-CR.repo
    time $YUMDNFBIN -y -q update openssl openssl-devel --disableplugin=priorities --enablerepo=cr >/dev/null 2>&1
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

yumfastmirror_check() {
  # disable yum fastmirror plugin if not enough detected system memory available
  # for yum fastmirror operation
  if [ -f /etc/yum/pluginconf.d/fastestmirror.conf ]; then
    if [ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -lt '1018000' ] && [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
      sed -i 's|enabled = 1|enabled = 0|' /etc/yum/pluginconf.d/fastestmirror.conf
    elif [[ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -lt '263000' ]]; then
      sed -i 's|enabled = 1|enabled = 0|' /etc/yum/pluginconf.d/fastestmirror.conf
    fi
  fi
}

mariadb_errorlogfix() {
  # disable custom mariadb log-error path due to changes in 10.0.29 & 10.1.21
  # https://jira.mariadb.org/browse/MDEV-11841
  if [ -f /etc/my.cnf ]; then
    MDB_LOGERRORCHECK=$(grep '^log-error=/var/log/mysqld.log' /etc/my.cnf)
    if [ "$MDB_LOGERRORCHECK" ]; then
      sed -i 's|^log-error=\/var\/log\/mysqld.log|#log-error=\/var\/log\/mysqld.log|g' /etc/my.cnf
    fi
  fi
}

expand_cmdprompt() {
  if [[ -z "$(grep 'PS1' /root/.bashrc)" ]]; then
    if [ "$(id -u)" -eq 0 ]; then 
      # you are root
      ORIG=$PS1
      # PS1="\e[40;1;37m[\A][\u@\H \w]\\$ \e[m " 
      echo 'export PS1="[\A][\u@\H \W]\\$ "' >> /root/.bashrc
      export PS1="[\A][\u@\H \W]\\$ "
    else
      ORIG=$PS1
      echo 'export PS1="[\A][\u@\H \W]\\$ "' >> /root/.bashrc
      export PS1="[\A][\u@\H \W]\\$ "
    fi
  fi
  if [[ "$(id -u)" -ne '0' ]]; then
    if [[ -z "$(grep 'PS1' $HOME/.bashrc)" ]]; then
      if [ "$(id -u)" -eq 0 ]; then 
        # you are root
        ORIG=$PS1
        # PS1="\e[40;1;37m[\A][\u@\H \w]\\$ \e[m " 
        echo 'export PS1="[\A][\u@\H \W]\\$ "' >> $HOME/.bashrc
        export PS1="[\A][\u@\H \W]\\$ "
      else
        ORIG=$PS1
        echo 'export PS1="[\A][\u@\H \W]\\$ "' >> $HOME/.bashrc
        export PS1="[\A][\u@\H \W]\\$ "
      fi
    fi
  fi
}

setup_pwdh() {
  if [[ -z "$(grep -w 'pwdh' /root/.bashrc)" ]]; then
    echo "alias pwdh='echo -n \"\$HOSTNAME\"; echo \" \$PWD\"'" >> /root/.bashrc
  fi
  if [[ "$(id -u)" -ne '0' ]]; then
    if [[ -z "$(grep -w 'pwdh' $HOME/.bashrc)" ]]; then
      echo "alias pwdh='echo -n \"\$HOSTNAME\"; echo \" \$PWD\"'" >> $HOME/.bashrc
    fi
  fi
}

cpcheck() {
  if [[ ! -f /proc/user_beancounters && -f /usr/bin/systemd-detect-virt && "$(/usr/bin/systemd-detect-virt)" = 'lxc' ]] || [[ ! -f /proc/user_beancounters && -f $(which virt-what) && $(virt-what | xargs | grep -o lxc) = 'lxc' ]]; then
    CHECK_LXD='y'
    if [[ -d /etc/profile.d && ! -f /etc/profile.d/locale.sh ]]; then
      echo "export LANG=en_US.UTF-8" >> /etc/profile.d/locale.sh
      echo "export LANGUAGE=en_US.UTF-8" >> /etc/profile.d/locale.sh
      source /etc/profile.d/locale.sh
    fi
  fi
  FIRSTINSTALL=$1
  if [[ "$FIRSTINSTALL" = 'initialinstall' ]]; then
    INITIALINSTALL='y'
  else
    INITIALINSTALL='n'
  fi
  autoupdate_lockcheck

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
switch_mariadb_repo_nus_mirror
service_wrapper_install

if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' ]] &&  [[ "$DNF_ENABLE" = [yY] ]]; then
  # yum -y -q install epel-release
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
fi

if [[ "$INITIALINSTALL" = [yY] ]]; then
  march_hostcheck
fi
yumfastmirror_check
fix_vartmp_stray_symlink
ovhkernelcheck
fileperm_fixes
cronpathadjust
crontabdisable_r
rclocalchecks
checkovzkernels
kernelchecks
pathfixes
apache_protect
setup_pwdh
cmupdatecheck
pzcat_install
csf_portflood
csf_udpfix
python_centossix_sclfix
disable_avahi
qrencode_setup
initial_pip_updates initial
jetpack_ip_whitelist_cronsetup
push_check_updates_cronsetup
cmsec_prewarm_cronsetup
autoupdate_cronsetup
tcp_bbr_setup
normalize_accept_encoding
rsync_backport_install
apply_terrapin_fix
apply_iconv_fix
mariadb_logrotate_clientfix
update_ius_repo silent

if [[ "$INITIALINSTALL" != [yY] ]]; then
  update_centos7_eol_repos
  fix_cve_2024_6387_openssh
  apply_terrapin_fix
  apply_iconv_fix
  march_hostcheck
  expand_cmdprompt
  setup_pwdh
  c7mariadb_tmpdir
  mariadb_openfilesfix
  mariadb_oomfix
  mariadb_errorlogfix
  yumfastmirror_check
  # axelcheck
  fileperm_fixes
  selinxcheck
  setupemailcheck
  checkovzkernels
  rclocalchecks
  kernelchecks
  centaltoff
  csfipsetcheck
  csf_portflood
  checkaliases
  checkcmdircmd
  dmotdcheck
  nvcheck
  cmupdatecheck
  brotli_rpm_notice
  multiphpcheck
  mjemalloc
  blockeditorcheck
  rpcnfsports
  fix_nginx_logrotate_domain_su
  fix_nginx_logrotate_domain_create
  fixlogrotate
  csf_distftp
  pureftpdupdates
  redisupdates
  leupdates
  memcachedupdatechecks
  xpowerby
  pathfixes
  sshdfixes
  auto_gitupdate
  figletcheck
  maintenance_confcheck
  axivo_remove
  disable_rpmforge
  forgefix
  ngxmodule_cleanups
  wpcompfix
  wp_config_update || true
  entropy_centosseven
  tcpcheck_centos
  remi_tweaks
  imagick_fixes
  apache_protect
  centossix_crsetup
  cfauthorigin_cronsetup
  if [[ "$LOWMEM_INSTALL" != [yY] ]]; then
    wgetver_check
  fi
  check_jemstatsfile
  nginx_mutexoff
  #fixphpfpm_includes
  if [[ -z "$SKIP_FIXPHPFPM_HTTPPROXY" || "$SKIP_FIXPHPFPM_HTTPPROXY" = 'n' ]]; then
    # skip fixphpfpm_httpproxy
    fixphpfpm_httpproxy
  fi
  fix_nginx_logrotate_el9
  fixlibmysqlclient_symlink
  fixnodejs_epel
  fixnginx_epel
  fixsclutils_epel
  fixlshw_rpmforge
  fixpercona_epel
  fixnoarch_percona
  fixsysbench_percona
  #fixclamav_epel
  nano_highlight
  checkwoff
  # checkipvsix runs from centmin.sh/centmin-cli.sh after custom_config.inc is
  # sourced, so persistent DISABLE_IPVSIX/FORCE_IPVFOUR overrides are seen
  if [[ -z "$SKIP_FIXWP_UPDATER" || "$SKIP_FIXWP_UPDATER" = 'n' ]]; then
    # skip fixwp_updater    
    fixwp_updater
  fi
  update_nginxconf
  update_nginx_sslbuffer
  nginx_systemd_switch
  fix_phpfpm_systemd_switch
  update_cmdshortcuts
  update_initphpfpm
  update_phpfpmconfg
  cityfan_fix
  if [[ -z "$SKIP_LIBC_FIX" || "$SKIP_LIBC_FIX" = 'n' ]]; then
    # skip libc_fix    
    libc_fix
  fi
  percona_telemetry_disable
  varnishfour_setup
  disablelogs
  nginxlargefile_fix
  fix_phperrorlogperm
  crontabdisable_r
  if [[ -z "$SKIP_PIP_UPDATES" || "$SKIP_PIP_UPDATES" = 'n' ]]; then
    # skip pip_updates    
    pip_updates
  fi
  ngx_gzipbuffersfix
  ngx_brotlibuffersfix
  ngxmaster_openfiles
  check_memcachedflush
  csf_smtpports
  csf_loadalert
  disable_varnishrepo
  pzcat_install
  redetect_tlsonethree
  dft_phpupstream
  python_centossix_sclfix
  disable_avahi
  qrencode_setup
  less_console_verbose
  opt_sslcache
  add_versionlocks
  symlink_setup_emailnotify
  symlink_setup_mariadb
  pureftpd_symlink_fix
  cfauthorigin_cronsetup
  if [[ -z "$SKIP_CSF_MAXMIND_REGO" || "$SKIP_CSF_MAXMIND_REGO" = 'n' ]]; then
    # skip csf_maxmind_rego    
    csf_maxmind_rego
  fi
  update_webp_inc
  phpmyadmin_composer_fix
  phpmyadmin_updater_fix
  imagemagick_heif || return $?
  fix_nasm
  update_cache_enabler_schemefix
  update_wp_query_maps
  jetpack_ip_whitelist_cronsetup
  lets_dst_root_ca_fix
  check_php_cainfo_file
  ngx_modern_ciphers_setup
  tcp_bbr_setup
  start_limit_burst_adjust
  fix_pure_ftpd_el8
  python_alternatives_setup
  check_and_fix_cache_keys
  fix_ftp_csf_ports
  setup_initial_csf_block_cronjob
  switch_mariadb_repo_rhel_paths
  switch_mariadbtenfive_archives
  switch_mariadbtenfour_archives
  switch_mariadbtenthree_archives
  switch_mariadbtentwo_archives
  switch_mariadbtenone_archives
  remove_anonymous_mysqlusers
  push_check_updates_cronsetup
  cmsec_prewarm_cronsetup
  autoupdate_cronsetup
  fix_wordpress_accept_encoding
  # PHP-FPM slots (inc/php_slot.inc): regenerate their nginx includes after a php.conf change
  if [[ -d /etc/centminmod/php-slots ]] && declare -F php_slot_nginx_sync >/dev/null; then
    php_slot_nginx_sync >/dev/null 2>&1 || echo "warning: PHP slot nginx includes not regenerated; run: centmin-cli.sh phpslot sync"
  fi
  normalize_accept_encoding
  elnine_perl_check
  rsync_backport_install
  fix_rsync_backport_redirect
  fix_mount_loop_sh
  fix_mount_loop_order
  if [ -f /etc/yum.repos.d/remi.repo ]; then
    fix_remi_repo_gpgcheck
  fi
  switch_nginx_uid
  opendkim_check_enabled
  disable_nginx_ocsp
  update_ius_repo silent
  perldbiexclude silent
  csf_el10_dependencies_install silent
fi
  return 0

}

flush_start_changes() {
  # each start rewrites config files (nginx.conf, sshd_config, csf.conf, custom_config.inc): a power loss
  # within about 30 seconds could leave them empty. A disk that hangs holds up the start for 10 seconds only
  [[ "$INITIALINSTALL" != [yY] ]] || return 0
  read -r -t 10 _ < <({ sync; echo; } 2>/dev/null &) ||
    echo "Warning: this server is still writing changed files to its disk. Do not power it off now"
}

histformat() {
  if [[ -z "$(grep HISTTIMEFORMAT /root/.bashrc)" ]]; then
    echo "HISTTIMEFORMAT=\"[%d.%m.%y] %T   \"" >> /root/.bashrc
    echo "export HISTSIZE=10000" >> /root/.bashrc
    echo "export HISTTIMEFORMAT" >> /root/.bashrc
  fi
  if [[ "$(id -u)" -ne '0' ]]; then
    if [[ -z "$(grep HISTTIMEFORMAT $HOME/.bashrc)" ]]; then
      echo "HISTTIMEFORMAT=\"[%d.%m.%y] %T   \"" >> $HOME/.bashrc
      echo "export HISTSIZE=10000" >> $HOME/.bashrc
      echo "export HISTTIMEFORMAT" >> $HOME/.bashrc
    fi
  fi
}

setupdate() {
cat > "/usr/bin/cminfo_updater"<<EOF
#!/bin/bash
# verified TLS download to a temp file: a failed or bad download keeps the
# current /usr/bin/cminfo instead of leaving it missing or broken
CMINFO_TMP=\$(mktemp /usr/bin/.cminfo.XXXXXX) || exit 1
if wget -q -O "\$CMINFO_TMP" https://raw.githubusercontent.com/centminmod/centminmod/${branchname}/tools/cminfo.sh && head -n1 "\$CMINFO_TMP" | grep -q '^#!/bin/bash' && bash -n "\$CMINFO_TMP"; then
  chmod 0700 "\$CMINFO_TMP" && mv -f "\$CMINFO_TMP" /usr/bin/cminfo
else
  rm -f "\$CMINFO_TMP"
fi
EOF

chmod 0700 /usr/bin/cminfo_updater

# insert itself into cronjob for auto updates
if [ ! -f /usr/bin/crontab ]; then
  time $YUMDNFBIN -y -q install cronie${DISABLEREPO_DNF}
    if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
      service crond restart
      chkconfig crond on
    else
      systemctl restart crond.service
      systemctl enable crond.service
    fi  
fi

if [ ! -f /usr/bin/sar ]; then
  time $YUMDNFBIN -y -q install sysstat${DISABLEREPO_DNF}
    if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
      service sysstat restart
      chkconfig sysstat on
    else
      systemctl restart sysstat.service
      systemctl enable sysstat.service
    fi    
fi

if [[ -z "$(crontab -l 2>&1 | grep cminfo_updater)" ]]; then
    crontab -l > cronjoblist
    mkdir -p /etc/centminmod/cronjobs
    cp cronjoblist /etc/centminmod/cronjobs/cronjoblist-before-setupdate-cminfo-updater-setup-${DT}.txt
    echo "0 */4 * * * /usr/bin/cminfo_updater 2>/dev/null" >> cronjoblist
    crontab cronjoblist
    rm -rf cronjoblist
    crontab -l
fi
}
