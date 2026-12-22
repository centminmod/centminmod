nginx_maintenance_on(){
    # if you set /etc/centminmod/custom_config.inc file to
    # NGINX_UPDATEMAINTENANCE=y
    # then whenever you run nginx upgrade, you put all sites
    # on server into 503 maintenance mode first and once
    # updated, disable 503 maintenance mod after
    if [[ "$NGINX_UPDATEMAINTENANCE" = [yY] ]]; then
        if [ -f /usr/bin/sitestatus ]; then
            # sitestatus reloads nginx, and a reload nginx rejects still exits 0
            if ! /usr/local/sbin/nginx -t >/dev/null 2>&1; then
                cecho "WARNING: maintenance mode skipped: the running nginx cannot load the updated config until the new build is installed" $boldyellow
                return 0
            fi
            nginx_maintenance_active=y
            /usr/bin/sitestatus off
        fi
    fi
}

nginx_maintenance_off(){
    if [[ "$nginx_maintenance_active" = y ]]; then
        /usr/bin/sitestatus on || return $?
        nginx_maintenance_active=n
    fi
}

# Menu 4 rollback point. Taken before the first live config edit: checkmap
# and configure already rewrite live config, dynamic-modules.conf and module
# files before compiling. It is kept after a successful upgrade as the
# previous build.
nginx_upgrade_snapshot() {
    local snap="${NGINXBACKUPDIR:-/usr/local/nginxbackup}/upgrade-snapshot" d awslc nvr hdr rpmfile
    rm -rf -- "$snap" || return 1
    mkdir -p -- "$snap" || return 1
    cp -a /usr/local/sbin/nginx "$snap/nginx" || return 1
    for d in conf modules; do
        [[ ! -d "/usr/local/nginx/$d" ]] || cp -a "/usr/local/nginx/$d" "$snap/$d" || return 1
    done
    # AWS-LC's shared libraries (unversioned sonames) are replaced when menu 4
    # rebuilds AWS-LC: keep the current ones with the binary that uses them.
    # The path is recorded here so nginx_upgrade_restore needs no settings
    # (tools/autoupdate.sh extracts only that function).
    awslc="${AWS_LC_DIR:-/opt}"
    awslc="${awslc%/}/aws-lc-install"
    if [[ -d "$awslc" ]]; then
        mkdir "$snap/aws-lc-install" && cp -a "$awslc/." "$snap/aws-lc-install/" || return 1
        printf '%s\n' "$awslc" > "$snap/aws-lc-prefix" || return 1
        # the aws-lc-custom RPM record that describes these files (none for a
        # source build), and the RPM itself when its cached copy is the
        # installed package (same header digest: after an AWS-LC version bump
        # AWS_LC_RPMS may no longer list it), so a restore can make the record
        # match the restored files
        if [[ "$awslc" = /opt/aws-lc-install ]] && declare -F aws_lc_rpm_installed >/dev/null && aws_lc_rpm_installed; then
            nvr=${AWS_LC_RPM_INSTALLED:+aws-lc-custom-$AWS_LC_RPM_INSTALLED}
            printf '%s\n' "${nvr:-none}" > "$snap/aws-lc-rpm" || return 1
            rpmfile="${DIR_TMP:-/svr-setup}/aws-lc-rpms/$nvr.x86_64.rpm"
            hdr=$(rpm -q --qf '%{SHA256HEADER}' aws-lc-custom 2>/dev/null)
            if [[ -n "$nvr" && "$hdr" =~ ^[0-9a-f]{64}$ && -f "$rpmfile" && "$(rpm -qp --qf '%{SHA256HEADER}' "$rpmfile" 2>/dev/null)" = "$hdr" ]]; then
                cp -a "$rpmfile" "$snap/aws-lc.rpm" || return 1
            fi
        fi
    fi
    # configure installs the Lua libraries (lua-resty-core, lua-resty-lock, ...) before
    # the build: keep the ones matching the current binary's Lua modules
    # (their contents, also when the lua directory is a symlink)
    if [[ -d /usr/local/nginx-dep/lib/lua ]]; then
        mkdir "$snap/nginx-dep-lua" && cp -a /usr/local/nginx-dep/lib/lua/. "$snap/nginx-dep-lua/" || return 1
    fi
    nginx_snapshot_ready=y
}

# Put the snapshot back by renaming whole directories, so nginx never reads a
# half-restored module set or config. Replaced copies are kept as .failed-DT.
nginx_upgrade_restore() {
    local snap="${NGINXBACKUPDIR:-/usr/local/nginxbackup}/upgrade-snapshot" d awslc lua rec now
    local failed=".failed-${DT:-$(date +%d%m%y-%H%M%S)}"
    [[ "$nginx_snapshot_ready" = y && -f "$snap/nginx" ]] || return 1
    # the AWS-LC libraries saved with the build, before the binary that loads them
    if [[ -f "$snap/aws-lc-prefix" && -d "$snap/aws-lc-install" ]]; then
        awslc=$(head -n1 "$snap/aws-lc-prefix")
        [[ "$awslc" = /*/aws-lc-install ]] || return 1
        if ! diff -rq --no-dereference "$snap/aws-lc-install" "$awslc" >/dev/null 2>&1; then
            rm -rf -- "$awslc.restore" || return 1
            cp -a "$snap/aws-lc-install" "$awslc.restore" || return 1
            if [[ -e "$awslc" || -L "$awslc" ]]; then
                mv -- "$awslc" "$awslc$failed" || return 1
            fi
            if ! mv -- "$awslc.restore" "$awslc"; then
                [[ ! -e "$awslc$failed" && ! -L "$awslc$failed" ]] || mv -- "$awslc$failed" "$awslc"
                return 1
            fi
            # make the aws-lc-custom record match the restored files; a failure
            # only warns, so nginx recovery goes on
            if [[ -f "$snap/aws-lc-rpm" ]]; then
                rec=$(head -n1 "$snap/aws-lc-rpm")
                now=$(rpm -q --qf '%{NAME}-%{VERSION}-%{RELEASE}' aws-lc-custom 2>/dev/null) || now=none
                if [[ "$now" != "$rec" && "$rec" != none && -f "$snap/aws-lc.rpm" ]]; then
                    rpm -U --oldpackage --replacepkgs --justdb --nodeps --noscripts "$snap/aws-lc.rpm" ||
                        echo "WARNING: could not restore the $rec package record: run rpm -e --justdb --nodeps aws-lc-custom"
                elif [[ "$now" != "$rec" && "$now" != none ]]; then
                    rpm -e --justdb --nodeps --noscripts aws-lc-custom ||
                        echo "WARNING: could not remove the $now package record: run rpm -e --justdb --nodeps aws-lc-custom"
                fi
            fi
        fi
    fi
    # the Lua libraries saved with the build, before the binary whose Lua modules use them
    lua=/usr/local/nginx-dep/lib/lua
    if [[ -d "$snap/nginx-dep-lua" ]] && ! diff -rq --no-dereference "$snap/nginx-dep-lua" "$lua" >/dev/null 2>&1; then
        rm -rf -- "$lua.restore" || return 1
        cp -a "$snap/nginx-dep-lua" "$lua.restore" || return 1
        if [[ -e "$lua" || -L "$lua" ]]; then
            mv -- "$lua" "$lua$failed" || return 1
        fi
        if ! mv -- "$lua.restore" "$lua"; then
            [[ ! -e "$lua$failed" && ! -L "$lua$failed" ]] || mv -- "$lua$failed" "$lua"
            return 1
        fi
    fi
    if ! cmp -s "$snap/nginx" /usr/local/sbin/nginx; then
        cp -a "$snap/nginx" /usr/local/sbin/nginx.restore || return 1
        mv -f /usr/local/sbin/nginx.restore /usr/local/sbin/nginx || return 1
    fi
    for d in conf modules; do
        [[ -d "$snap/$d" ]] || continue
        # unchanged since the snapshot: nothing to swap
        ! diff -rq --no-dereference "$snap/$d" "/usr/local/nginx/$d" >/dev/null 2>&1 || continue
        rm -rf -- "/usr/local/nginx/$d.restore" || return 1
        cp -a "$snap/$d" "/usr/local/nginx/$d.restore" || return 1
        if [[ -e "/usr/local/nginx/$d" ]]; then
            mv -- "/usr/local/nginx/$d" "/usr/local/nginx/$d$failed" || return 1
        fi
        mv -- "/usr/local/nginx/$d.restore" "/usr/local/nginx/$d" || return 1
    done
    /usr/local/sbin/nginx -t
}

# Bring the previous nginx back after a failed install or binary swap.
nginx_upgrade_recover() {
    local pid_file=/usr/local/nginx/logs/nginx.pid current deadline
    current=$(cat "$pid_file" 2>/dev/null)
    if [[ "$nginx_old_pid" =~ ^[1-9][0-9]*$ && "$current" =~ ^[1-9][0-9]*$ && "$current" != "$nginx_old_pid" ]] && kill -0 "$nginx_old_pid" 2>/dev/null; then
        # Both masters exist after USR2. HUP makes the old master start workers
        # again without re-reading config; QUIT the new master, and the old one
        # takes back the pid file.
        [[ "$nginx_winch_sent" != y ]] || kill -HUP "$nginx_old_pid"
        kill -QUIT "$current" 2>/dev/null
        deadline=$((SECONDS + 30))
        while kill -0 "$current" 2>/dev/null && (( SECONDS < deadline )); do
            sleep 1
        done
        if kill -0 "$current" 2>/dev/null; then
            # the failed build must not hold the pid file for long requests: fast shutdown
            kill -TERM "$current" 2>/dev/null
            deadline=$((SECONDS + 10))
            while kill -0 "$current" 2>/dev/null && (( SECONDS < deadline )); do
                sleep 1
            done
        fi
        # leave the pid files alone while the new master still owns them
        ! kill -0 "$current" 2>/dev/null || return 1
        deadline=$((SECONDS + 10))
        until [[ "$(cat "$pid_file" 2>/dev/null)" = "$nginx_old_pid" ]] || (( SECONDS >= deadline )); do
            sleep 1
        done
    fi
    nginx_upgrade_restore || return 1
    current=$(cat "$pid_file" 2>/dev/null)
    if ! { [[ "$current" =~ ^[1-9][0-9]*$ ]] && kill -0 "$current" 2>/dev/null; } && nginx_master_ready "$nginx_old_pid"; then
        # the pid file names no live process: point it back at the old master
        echo "$nginx_old_pid" > "$pid_file" || return 1
        current=$nginx_old_pid
    fi
    [[ "$(cat "${pid_file}.oldbin" 2>/dev/null)" != "$current" ]] || rm -f "${pid_file}.oldbin"
    if ! nginx_master_ready "$current"; then
        # the restored files are in place, so reloading or restarting is safe
        if [[ -n "$nginx_old_pid" && "$current" = "$nginx_old_pid" ]] && kill -0 "$current" 2>/dev/null; then
            kill -HUP "$current"
        else
            service nginx restart
        fi
        deadline=$((SECONDS + 30))
        until nginx_master_ready "$(cat "$pid_file" 2>/dev/null)"; do
            (( SECONDS < deadline )) || return 1
            sleep 1
        done
    fi
}

# Report a failed menu 4 run, restore the previous build when nginx files
# changed, and leave maintenance mode once the previous nginx is serving.
nginx_upgrade_failed() {
    local status=$1 snap="${NGINXBACKUPDIR:-/usr/local/nginxbackup}/upgrade-snapshot" serving=n out
    [[ "$nginx_upgrade_reported" = y ]] && return 0
    nginx_upgrade_reported=y
    [[ "$status" -eq 0 && "$nginx_maintenance_active" != y ]] && return 0
    echo
    cecho "Nginx upgrade failed (status $status) at stage: $nginx_upgrade_stage" $boldyellow
    case "$nginx_upgrade_stage" in
        prepare)
            serving=y
            cecho "  nginx was not changed." $boldyellow ;;
        configure)
            # configure edits the live config and modules before compiling;
            # after a restore that worked, show only its warnings (aws-lc-custom record)
            if out=$(nginx_upgrade_restore 2>&1); then
                serving=y
                printf '%s\n' "$out" | grep '^WARNING'
                cecho "  nginx config and modules restored; the running nginx was not changed." $boldyellow
            else
                printf '%s\n' "$out"
                cecho "  Could not restore nginx config and modules from $snap" $boldyellow
            fi ;;
        install|swap)
            # name TLS key exchange settings the new build rejects, if any
            ! declare -F nginx_pq_groups_warnings >/dev/null || nginx_pq_groups_warnings
            if nginx_upgrade_recover; then
                serving=y
                cecho "  The previous nginx build was restored and is running." $boldyellow
            else
                cecho "  Automatic restore failed. The previous build is in $snap" $boldyellow
                cecho "  (nginx binary, conf and modules, plus aws-lc-install for the path in aws-lc-prefix" $boldyellow
                cecho "  and nginx-dep-lua for /usr/local/nginx-dep/lib/lua when present); restore them and start nginx." $boldyellow
                cecho "  After restoring aws-lc-install, compare rpm -q aws-lc-custom (without .x86_64) with the snapshot's" $boldyellow
                cecho "  aws-lc-rpm. If they differ, run rpm -U --justdb --nodeps --oldpackage --replacepkgs $snap/aws-lc.rpm" $boldyellow
                cecho "  when that file exists, else rpm -e --justdb --nodeps aws-lc-custom" $boldyellow
            fi ;;
        live)
            serving=y
            cecho "  The new nginx is running; a later step failed, see the log above." $boldyellow ;;
    esac
    if [[ "$nginx_maintenance_active" = y ]]; then
        if [[ "$serving" = y ]] && nginx_maintenance_off >/dev/null 2>&1; then
            cecho "  Maintenance mode turned off." $boldyellow
        else
            cecho "  Maintenance mode is still ON. After fixing, run: /usr/bin/sitestatus on" $boldyellow
        fi
    fi
    return 0
}

# Remove old nginx, OpenSSL, LibreSSL and PCRE source tarballs and directories
# from $DIR_TMP, keeping the versions this build uses. Only names with a version
# number after the prefix are touched (not openssl-quic-nginx, openssl-tls1.3,
# pcre2-*, freenginx-* or Angie), and an empty version variable keeps its family.
nginx_source_cleanup() {
    local entry name
    [[ -n "$DIR_TMP" && -d "$DIR_TMP" && -n "$ngver" ]] || return 0
    for entry in "$DIR_TMP"/nginx-1.* "$DIR_TMP"/openssl-[0-9]* "$DIR_TMP"/libressl-[0-9]* "$DIR_TMP"/pcre-[0-9]*; do
        [[ -e "$entry" || -L "$entry" ]] || continue
        name=${entry##*/}
        case "$name" in
            "nginx-${ngver}"|"nginx-${ngver}".*) continue ;;
            "openssl-${OPENSSL_VERSION}"*|"libressl-${LIBRESSL_VERSION}"*) continue ;;
            "pcre-${PCRE_VERSION}"*|"pcre-${NGINX_PCREVER:-$PCRE_VERSION}"*) continue ;;
        esac
        echo "removing old source: $entry"
        rm -rf -- "$entry"
    done
}

pcre_check_nginx(){
    # checks for $NGINX_PCRE_TWO='y'
    {
    if [[ "$NGINX_PCRE_TWO" = [yY] ]]; then
        echo
        echo "nginx -V"
        nginx -V 2>&1 | fold -w 80 -s
        echo
        echo "nginx -t"
        nginx -t
        echo
        echo "ldd $(which nginx)"
        ldd $(which nginx)
        if [ -f /usr/bin/readelf ]; then
            echo
            echo "readelf -d $(which nginx) | grep 'R.*PATH'"
            readelf -d $(which nginx) | grep 'R.*PATH'
        fi
        echo
        echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libpcre2-8"
        PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libpcre2-8
        echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion atomic_ops"
        PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion atomic_ops
        # if [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
        #     echo "PKG_CONFIG_PATH='/opt/el-compat-quic/lib/pkgconfig/' pkg-config --modversion libssl"
        #     PKG_CONFIG_PATH='/opt/el-compat-quic/lib/pkgconfig/' pkg-config --modversion libssl
        #     echo "PKG_CONFIG_PATH='/opt/el-compat-quic/lib/pkgconfig/' pkg-config --modversion libcrypto"
        #     PKG_CONFIG_PATH='/opt/el-compat-quic/lib/pkgconfig/' pkg-config --modversion libcrypto
        # fi
        if [[ "$NGINX_LIBBROTLI" = [yY] ]]; then
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libbrotlienc"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libbrotlienc
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libbrotlidec"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libbrotlidec
        fi
        if [[ "$NGINX_ZSTD" = [yY] ]]; then
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libzstd"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libzstd
        fi
        if [[ "$NGINX_MODSECURITY" = [yY] ]]; then
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion modsecurity"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion modsecurity
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libmaxminddb"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libmaxminddb
        fi
        if [[ "$ORESTY_LUANGINX" = [yY] ]]; then
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion luajit"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion luajit
        fi
        if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] ]]; then
            echo
            echo "--------------------------------"
            echo "Nginx PCRE2 config check #2:"
            echo "--------------------------------"
            echo "DETECT_NGXVER=$DETECT_NGXVER"
            echo "NGINX_PCRE_DYNAMIC=$NGINX_PCRE_DYNAMIC"
            echo "NGINX_PCRE_TWO=$NGINX_PCRE_TWO"
            echo "PCRETWO_DISABLEOPT=$PCRETWO_DISABLEOPT"
            if [ -f /etc/centminmod/custom_config.inc ]; then
                echo "Check /etc/centminmod/custom_config.inc relevant variables:"
                grep -E 'NGINX_PCRE|NGINX_MODSECURITY|ORESTY_LUANGINX' /etc/centminmod/custom_config.inc
            fi
            echo "TLSTHREEOPT=$TLSTHREEOPT"
            echo "OPENSSL_TLSONETHREE=$OPENSSL_TLSONETHREE"
            echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
            echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
            echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
            echo "OPENSSL_VERSION=$OPENSSL_VERSION"
            echo "HTTPTWOOPT=$HTTPTWOOPT"
            echo "ECNISTP_CHECK=$ECNISTP_CHECK"
            echo "ECNISTP_OPT=$ECNISTP_OPT"
            echo "ECNISTP_ENDIAN=$ECNISTP_ENDIAN"
            echo "NGINX_MIMALLOC=$NGINX_MIMALLOC"
            echo "NGINX_MIMALLOC_VERSION=$NGINX_MIMALLOC_VERSION"
            # if [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
            #     echo
            #     echo "Check ${DIR_TMP}/${OPENSSL_QUIC_DIR}"
            #     echo "ls -lah ${DIR_TMP}/${OPENSSL_QUIC_DIR}"
            #     ls -lah "${DIR_TMP}/${OPENSSL_QUIC_DIR}"
            # fi
            echo
            echo "ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'"
            ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'
        fi
        echo
    elif [[ "$NGINX_PCRE_TWO" != [yY] ]]; then
        echo
        echo "nginx -V"
        nginx -V 2>&1 | fold -w 80 -s
        echo
        echo "nginx -t"
        nginx -t
        echo
        echo "ldd $(which nginx)"
        ldd $(which nginx)
        echo
        echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libpcre"
        PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libpcre
        echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion atomic_ops"
        PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion atomic_ops
        # if [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
        #     echo "PKG_CONFIG_PATH='/opt/el-compat-quic/lib/pkgconfig/' pkg-config --modversion libssl"
        #     PKG_CONFIG_PATH='/opt/el-compat-quic/lib/pkgconfig/' pkg-config --modversion libssl
        #     echo "PKG_CONFIG_PATH='/opt/el-compat-quic/lib/pkgconfig/' pkg-config --modversion libcrypto"
        #     PKG_CONFIG_PATH='/opt/el-compat-quic/lib/pkgconfig/' pkg-config --modversion libcrypto
        # fi
        if [[ "$NGINX_LIBBROTLI" = [yY] ]]; then
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libbrotlienc"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libbrotlienc
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libbrotlidec"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libbrotlidec
        fi
        if [[ "$NGINX_ZSTD" = [yY] ]]; then
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libzstd"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libzstd
        fi
        if [[ "$NGINX_MODSECURITY" = [yY] ]]; then
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion modsecurity"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion modsecurity
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libmaxminddb"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion libmaxminddb
        fi
        if [[ "$ORESTY_LUANGINX" = [yY] ]]; then
            echo "PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion luajit"
            PKG_CONFIG_PATH='/usr/local/nginx-dep/lib/pkgconfig/' pkg-config --modversion luajit
        fi
        if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" != [yY] ]]; then
            echo
            echo "--------------------------------"
            echo "Nginx PCRE config check #2:"
            echo "--------------------------------"
            echo "DETECT_NGXVER=$DETECT_NGXVER"
            echo "NGINX_PCRE_DYNAMIC=$NGINX_PCRE_DYNAMIC"
            echo "NGINX_PCRE_TWO=$NGINX_PCRE_TWO"
            echo "PCRETWO_DISABLEOPT=$PCRETWO_DISABLEOPT"
            if [ -f /etc/centminmod/custom_config.inc ]; then
                echo "Check /etc/centminmod/custom_config.inc relevant variables:"
                grep -E 'NGINX_PCRE|NGINX_MODSECURITY|ORESTY_LUANGINX' /etc/centminmod/custom_config.inc
            fi
            echo "TLSTHREEOPT=$TLSTHREEOPT"
            echo "OPENSSL_TLSONETHREE=$OPENSSL_TLSONETHREE"
            echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
            echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
            echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
            echo "OPENSSL_VERSION=$OPENSSL_VERSION"
            echo "HTTPTWOOPT=$HTTPTWOOPT"
            echo "ECNISTP_CHECK=$ECNISTP_CHECK"
            echo "ECNISTP_OPT=$ECNISTP_OPT"
            echo "ECNISTP_ENDIAN=$ECNISTP_ENDIAN"
            echo "NGINX_MIMALLOC=$NGINX_MIMALLOC"
            echo "NGINX_MIMALLOC_VERSION=$NGINX_MIMALLOC_VERSION"
            # if [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
            #     echo
            #     echo "Check ${DIR_TMP}/${OPENSSL_QUIC_DIR}"
            #     echo "ls -lah ${DIR_TMP}/${OPENSSL_QUIC_DIR}"
            #     ls -lah "${DIR_TMP}/${OPENSSL_QUIC_DIR}"
            # fi
            echo
            echo "ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'"
            ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'
        fi
        echo
    fi
    if [[ "$NGX_LDMOLD" = [yY] ]]; then
        echo 'readelf -p .comment $(which nginx)'
        readelf -p .comment $(which nginx)
    fi
    } 2>&1 | tee "${CENTMINLOGDIR}/nginx_pcre_checks_${DT}.log"
}

check_requestscheme() {
# check for REQUEST_SCHEME parameter added in nginx 1.9.2 
# add it if it doesn't exist in fastcgi_param and php include files
for f in "$(grep -Rl 'fastcgi_param  SERVER_PROTOCOL    \$server_protocol;' /usr/local/nginx/conf/*)"; 
  do
    # only proceed with routine if the file referenced in $f variable exists
    if [ -f "$f" ]; then
        echo "$f"
        ff=$(grep 'REQUEST_SCHEME' "$f")
        fff=$(grep 'https if_not_empty' "$f")
        if [[ -z "$ff" && -z "$fff" ]]; then
        sed -i "s|fastcgi_param  SERVER_PROTOCOL    \$server_protocol;|fastcgi_param  SERVER_PROTOCOL    \$server_protocol;\nfastcgi_param  REQUEST_SCHEME     \$scheme;\nfastcgi_param  HTTPS              \$https     if_not_empty;|" "$f"
        elif [[ -z "$ff" && "$fff" ]]; then
            sed -i "s|fastcgi_param  SERVER_PROTOCOL    \$server_protocol;|fastcgi_param  SERVER_PROTOCOL    \$server_protocol;\nfastcgi_param  REQUEST_SCHEME     \$scheme;|" "$f"
        fi
    fi
done

## DOES NOT WORK due to invalid version comparison for 2 dot
## numbers i.e. 2.0.0 < 1.9.1 would return false
# # check for REQUEST_SCHEME parameter added in nginx 1.9.2 
# # if nginx upgrade or downgrade is less than 1.9.2 comment out
# # REQUEST_SCHEME, if greater or equal to 1.9.2 uncomment
# for f in $(grep -Rl 'REQUEST_SCHEME' /usr/local/nginx/conf/*); 
#   do
#     echo "$f"
#     if [[ "$(expr $ngver \<= 1.9.1)" = 1 ]]; then
#         sed -i "s|fastcgi_param  REQUEST_SCHEME|#fastcgi_param  REQUEST_SCHEME|" $f
#     elif [[ "$(expr $ngver \>= 1.9.2)" = 1 ]]; then
#         sed -i "s|#fastcgi_param  REQUEST_SCHEME|fastcgi_param  REQUEST_SCHEME|" $f
#     fi
# done
}

checkgeoip() {
    GEOIP_CHECK=$(nginx -V 2>&1 | grep geoip)

    if [[ ! -z "$GEOIP_CHECK" && "$(grep 'NGINX_GEOIP=n' "${SCRIPT_DIR}/centmin.sh")" ]]; then
        cecho "Detected existing Nginx has NGINX_GEOIP=y enabled" $boldyellow
        cecho "however, you are recompiling Nginx with NGINX_GEOIP=n" $boldyellow
        cecho "Is this incorrect and you want to set NGINX_GEOIP=y enabled ? " $boldyellow
        read -ep "Answer y or n. Typing y will set NGINX_GEOIP=y [y/n]: " setgeoip
        if [[ "$setgeoip" = [yY] ]]; then
            NGINX_GEOIP=y 
        fi
    fi
}

checkmap() {
VTSHTTP_INCLUDECHECK=$(grep '/usr/local/nginx/conf/vts_http.conf' /usr/local/nginx/conf/nginx.conf)
VTSMAIN_INCLUDECHECK=$(grep '/usr/local/nginx/conf/vts_mainserver.conf' /usr/local/nginx/conf/conf.d/virtual.conf)

if [[ -z "$VTSHTTP_INCLUDECHECK" ]]; then
    if [[ "$NGINX_VHOSTSTATS" = [yY] ]]; then
        sed -i 's/http {/http { \ninclude \/usr\/local\/nginx\/conf\/vts_http.conf;/g' /usr/local/nginx/conf/nginx.conf
    else
        sed -i 's/http {/http { \ninclude \/usr\/local\/nginx\/conf\/vts_http.conf;/g' /usr/local/nginx/conf/nginx.conf
    fi
else
    if [[ "$NGINX_VHOSTSTATS" = [yY] ]]; then
        if [[ "$(grep '#include /usr/local/nginx/conf/vts_http.conf' /usr/local/nginx/conf/nginx.conf)" ]]; then
        sed -i 's/#include \/usr\/local\/nginx\/conf\/vts_http.conf/include \/usr\/local\/nginx\/conf\/vts_http.conf/g' /usr/local/nginx/conf/nginx.conf
        fi
        if [[ "$(grep '#include /usr/local/nginx/conf/vts_mainserver.conf' /usr/local/nginx/conf/conf.d/virtual.conf)" ]]; then
        sed -i 's|#include \/usr\/local\/nginx\/conf\/vts_mainserver.conf|include \/usr\/local\/nginx\/conf\/vts_mainserver.conf|g' /usr/local/nginx/conf/conf.d/virtual.conf
        fi
    else
        if [[ "$(grep '^include /usr/local/nginx/conf/vts_http.conf' /usr/local/nginx/conf/nginx.conf)" ]]; then
        sed -i 's/include \/usr\/local\/nginx\/conf\/vts_http.conf/#include \/usr\/local\/nginx\/conf\/vts_http.conf/g' /usr/local/nginx/conf/nginx.conf
        fi
        if [[ "$(grep '^include /usr/local/nginx/conf/vts_mainserver.conf' /usr/local/nginx/conf/conf.d/virtual.conf)" ]]; then
        sed -i 's|^include \/usr\/local\/nginx\/conf\/vts_mainserver.conf|#include \/usr\/local\/nginx\/conf\/vts_mainserver.conf|g' /usr/local/nginx/conf/conf.d/virtual.conf
        fi        
    fi    
fi

if [[ -z "$VTSMAIN_INCLUDECHECK" ]]; then
    if [[ "$NGINX_VHOSTSTATS" = [yY] ]]; then
        sed -i 's/include \/usr\/local\/nginx\/conf\/errorpage.conf;/include \/usr\/local\/nginx\/conf\/errorpage.conf; \ninclude \/usr\/local\/nginx\/conf\/vts_mainserver.conf;/g' /usr/local/nginx/conf/conf.d/virtual.conf
        sed -i 's|#include \/usr\/local\/nginx\/conf\/vts_mainserver.conf|include \/usr\/local\/nginx\/conf\/vts_mainserver.conf|' /usr/local/nginx/conf/conf.d/virtual.conf
    else
        sed -i 's/include \/usr\/local\/nginx\/conf\/errorpage.conf;/include \/usr\/local\/nginx\/conf\/errorpage.conf; \n#include \/usr\/local\/nginx\/conf\/vts_mainserver.conf;/g' /usr/local/nginx/conf/conf.d/virtual.conf
        sed -i 's|include \/usr\/local\/nginx\/conf\/vts_mainserver.conf|#include \/usr\/local\/nginx\/conf\/vts_mainserver.conf|' /usr/local/nginx/conf/conf.d/virtual.conf
    fi
fi

if [[ ! -f /usr/local/nginx/conf/vts_http.conf ]]; then
    \cp "$CUR_DIR/config/nginx/vts_http.conf" /usr/local/nginx/conf/vts_http.conf
fi

if [[ ! -f /usr/local/nginx/conf/vts_mainserver.conf ]]; then
    \cp "$CUR_DIR/config/nginx/vts_mainserver.conf" /usr/local/nginx/conf/vts_mainserver.conf
fi

if [[ ! -f /usr/local/nginx/conf/vts_server.conf ]]; then
    \cp "$CUR_DIR/config/nginx/vts_server.conf" /usr/local/nginx/conf/vts_server.conf
fi

if [[ "$NGINX_VHOSTSTATS" = [yY] ]]; then
    if [[ "$(grep '^#vhost_traffic_status_zone' /usr/local/nginx/conf/vts_http.conf)" ]]; then
    sed -i 's/#vhost_traffic_status_zone/vhost_traffic_status_zone/' /usr/local/nginx/conf/vts_http.conf
    fi
    if [[ "$(grep '^#vhost_traffic_status_dump' /usr/local/nginx/conf/vts_http.conf)" ]]; then
    sed -i 's/#vhost_traffic_status_dump/vhost_traffic_status_dump/' /usr/local/nginx/conf/vts_http.conf
    fi
    if [[ "$(grep '^#vhost_traffic_status on' /usr/local/nginx/conf/vts_server.conf)" ]]; then
    sed -i 's/#vhost_traffic_status on/vhost_traffic_status on/' /usr/local/nginx/conf/vts_server.conf
    fi
else
    if [[ "$(grep '^vhost_traffic_status_zone' /usr/local/nginx/conf/vts_http.conf)" ]]; then
    sed -i 's/vhost_traffic_status_zone/#vhost_traffic_status_zone/' /usr/local/nginx/conf/vts_http.conf
    fi
    if [[ "$(grep '^vhost_traffic_status_dump' /usr/local/nginx/conf/vts_http.conf)" ]]; then
    sed -i 's/vhost_traffic_status_dump/#vhost_traffic_status_dump/' /usr/local/nginx/conf/vts_http.conf
    fi
    if [[ "$(grep '^vhost_traffic_status on' /usr/local/nginx/conf/vts_server.conf)" ]]; then
    sed -i 's/vhost_traffic_status on/#vhost_traffic_status on/' /usr/local/nginx/conf/vts_server.conf
    fi
fi

MAPCHECK=$(grep '/usr/local/nginx/conf/fastcgi_param_https_map.conf' /usr/local/nginx/conf/nginx.conf)

if [[ -z "$MAPCHECK" ]]; then
  sed -i 's/http {/http { \ninclude \/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;/g' /usr/local/nginx/conf/nginx.conf
fi

if [[ ! -f /usr/local/nginx/conf/fastcgi_param_https_map.conf ]]; then
  \cp "$CUR_DIR/config/nginx/fastcgi_param_https_map.conf" /usr/local/nginx/conf/fastcgi_param_https_map.conf
fi

if [[ -z "$(grep 'fastcgi_param HTTPS $server_https;' /usr/local/nginx/conf/php.conf)" ]]; then
  replace -s '#fastcgi_param HTTPS on;' 'fastcgi_param HTTPS $server_https;' -- /usr/local/nginx/conf/php.conf
fi
}

checknginxmodules() {
    axelsetup

if [ -f "${CM_INSTALLDIR}/inc/custom_config.inc" ]; then
    source "${CM_INSTALLDIR}/inc/custom_config.inc"
fi

if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
    # default is at /etc/centminmod/custom_config.inc
    dos2unix -q "${CONFIGSCANBASE}/custom_config.inc"
    source "${CONFIGSCANBASE}/custom_config.inc"
fi

if [ -f "${CM_INSTALLDIR}/inc/z_custom.inc" ]; then
    dos2unix -q "${CM_INSTALLDIR}/inc/z_custom.inc"
    source "${CM_INSTALLDIR}/inc/z_custom.inc"
fi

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

if [[ "$ORESTY_LUANGINX" = [yY] ]]; then
    # lua nginx 0.10.7 and lower not compatible with openssl 1.1.x branch
    # so fall back to 1.0.2 branch if lua nginx module is enabled
    OPENSSL_VERSION="$OPENSSL_VERSIONFALLBACK"
    OPENSSL_LINKFILE="openssl-${OPENSSL_VERSION}.tar.gz"
    OPENSSL_LINK="https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/${OPENSSL_LINKFILE}"
fi

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Check Nginx Modules"
    fi

    #################################################################################
    # detection routine to see if Nginx supports Dynamic modules from nginx 1.9.11+
    echo
    echo "NGX_DYNAMICCHECK nginx_upgrade.inc"
    pwd
    echo
    echo "nginx dynamic module support detected"
    echo
    if [ "$ngver" ]; then
        if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
            NGINX_DIRINSTALL="$DIR_TMP/freenginx-${ngver}"
        else
            NGINX_DIRINSTALL="$DIR_TMP/nginx-${ngver}"
        fi
    else
        if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
            NGINX_DIRINSTALL="$DIR_TMP/freenginx-${FREENGINX_VERSION}"
        else
            NGINX_DIRINSTALL="$DIR_TMP/nginx-${NGINX_VERSION}"
        fi
    fi

    NGX_DYNAMICCHECK=$(grep 'DYNAMIC_MODULES=' "$NGINX_DIRINSTALL/auto/options" >/dev/null 2>&1; echo $?)
    if [ "$NGX_DYNAMICCHECK" = '0' ]; then
        DYNAMIC_SUPPORT=y
    else
        # remove patches meant for 1.9.11 dynamic module support
        rm -rf "${DIR_TMP}lua-nginx-module-${ORESTY_LUANGINXVER}"
        rm -rf "${DIR_TMP}/${NGX_LUANGINXLINKFILE}"
    fi

cecho "Check for old ngx_pagespeed master branch existence" $boldyellow
if [[ -d "${DIR_TMP}/ngx_pagespeed-release-${NGXPGSPEED_VER}/ngx_pagespeed-master" || -d "${DIR_TMP}/incubator-pagespeed-ngx-master" ]]; then
    # rm -rf ${DIR_TMP}/ngx_pagespeed-release-${NGXPGSPEED_VER}
    rm -rf ${DIR_TMP}/ngx_pagespeed-release-*
    rm -rf ${DIR_TMP}/ngx_pagespeed-*
    rm -rf ${DIR_TMP}/release-1.9.32*
    rm -rf ${DIR_TMP}/incubator-pagespeed-ngx-master*
    nginxpgspeedtarball || return 1
fi

cecho "Check for missing nginx modules" $boldyellow

LIBRESSLDIR=$(tar -tzf "$DIR_TMP/${LIBRESSL_LINKFILE}" 2>&1 | head -1 | cut -f1 -d"/" | grep libressl)
if [[ ! -f "${DIR_TMP}/${LIBRESSL_LINKFILE}" || ! -d "${DIR_TMP}/${LIBRESSLDIR}" ]]; then
    libressldownload || return 1
elif [[ ! -f "${DIR_TMP}/${LIBRESSL_LINKFILE}" ]]; then
    libressldownload || return 1
fi

if [[ ! -f "${DIR_TMP}/${NGX_ZLIBLINKFILE}" || ! -d "${DIR_TMP}/zlib-${NGINX_ZLIBVER}" ]]; then
    nginxzlibtarball || return 1
fi

# get the PCRE2 source before OpenSSL or AWS-LC is rebuilt
if pcre_two_needed; then
    pcre_two_dir_check ngxupgrade || return 1
fi

if [[ ! -f "${DIR_TMP}/${NGX_FANCYINDEXLINKFILE}" || ! -f "${DIR_TMP}/${NGX_CACHEPURGEFILE}" || ! -f "${DIR_TMP}/${NGX_ACCESSKEYLINKFILE}" || ! -f "${DIR_TMP}/${NGX_CONCATLINKFILE}" || ! -f "${DIR_TMP}/${OPENSSL_LINKFILE}" || ! -f "${DIR_TMP}/${PCRELINKFILE}" || ! -f "${DIR_TMP}/${NGX_WEBDAVLINKFILE}" || ! -f "${DIR_TMP}/${NGX_HEADERSMORELINKFILE}" || ( "$NGINX_STICKY" = [yY] && ! -f "${DIR_TMP}/${NGX_STICKYLINKFILE}" ) || ! -f "${DIR_TMP}/${NGX_UPSTREAMCHECKLINKFILE}" || ! -f "${DIR_TMP}/${NGX_HTTPREDISLINKFILE}" ]] || [[ ! -d "${DIR_TMP}/${NGX_FANCYINDEXDIR}" || ! -d "${DIR_TMP}/${NGX_CACHEPURGEDIR}" || ! -d "${DIR_TMP}/nginx-accesskey-2.0.3" || ! -d "${DIR_TMP}/${NGX_CONCATDIR}" || ! -d "${DIR_TMP}/${OPENSSLDIR}" || ! -d "${DIR_TMP}/${PCRELINKDIR}" || ! -d "${DIR_TMP}/${NGX_WEBDAVLINKDIR}" || ! -d "${DIR_TMP}/${NGX_HEADERSMOREDIR}" || ! -d "${DIR_TMP}/${NGX_STICKYDIR}" || ! -d "${DIR_TMP}/${NGX_UPSTREAMCHECKDIR}" || ! -d "${DIR_TMP}/${NGX_HTTPREDISDIR}" ]]; then

    if [[ "$PARALLEL_MODE" = [yY] ]] && [[ "$(grep -c "processor" /proc/cpuinfo)" -gt '1' ]]; then
        ngxmoduletarball &
        local module_pid=$! openssl_pid="" download_status=0
        if [[ "$LIBRESSL_SWITCH" = 'n' ]]; then
            openssldownload &
            openssl_pid=$!
        fi
        # libressldownload &
        wait "$module_pid" || download_status=1
        if [[ "$openssl_pid" ]]; then
            wait "$openssl_pid" || download_status=1
        fi
        [[ "$download_status" -eq 0 ]] || return 1
    else
        ngxmoduletarball || return 1
        if [[ "$LIBRESSL_SWITCH" = 'n' ]]; then
            openssldownload || return 1
        fi
        # libressldownload
    fi
fi

cecho "Check for pagespeed nginx module download file" $boldyellow
# echo "${DIR_TMP}/${NGX_PAGESPEEDGITLINKFILE}"
# echo "$DIR_TMP/$LIBUNWIND_LINKDIR"
NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDLINKFILE}" 2>/dev/null | head -1 | cut -f1 -d"/")
if [[ ! -f "${DIR_TMP}/${NGX_PAGESPEEDGITLINKFILE}" || ! -d "$DIR_TMP/$NGXPGSPEED_DIR" ]]; then
    if [[ "$NGINX_PAGESPEED" = [yY] ]]; then
        nginxpgspeedtarball || return 1

    # determine top level extracted directory name for $DIR_TMP/${NGX_PAGESPEEDLINKFILE}
    NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDLINKFILE}" | head -1 | cut -f1 -d"/")
    fi
elif [[ ! -f "${DIR_TMP}/${NGX_PAGESPEEDGITLINKFILE}" ]]; then
    if [[ "$NGINX_PAGESPEED" = [yY] ]]; then
        nginxpgspeedtarball || return 1

    # determine top level extracted directory name for $DIR_TMP/${NGX_PAGESPEEDLINKFILE}
    NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDLINKFILE}" | head -1 | cut -f1 -d"/")
    fi
else
    if [[ "$NGINX_PAGESPEED" = [yY] ]]; then
        # determine top level extracted directory name for $DIR_TMP/${NGX_PAGESPEEDLINKFILE}
        NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDLINKFILE}" | head -1 | cut -f1 -d"/")
    fi
fi

cecho "Check for pagespeed PSOL library" $boldyellow
if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
    if [[ ! -f "$DIR_TMP/$NGXPGSPEED_DIR/${NGX_PAGESPEEDPSOLINKLFILE}" ]]; then
        nginxpgspeedtarball || return 1
    fi
fi

cecho "Check for gperf tools + libunwind download files" $boldyellow
if [[ ! -f "${DIR_TMP}/${LIBUNWIND_LINKFILE}" || ! -d "$DIR_TMP/$LIBUNWIND_LINKDIR" ]] || [[ ! -f "${DIR_TMP}/${GPERFTOOL_LINKFILE}" || ! -d "$DIR_TMP/$GPERFTOOL_LINKDIR" ]]; then
    if [[ "$GPERFTOOLS_SOURCEINSTALL" = [yY] ]]; then
        gperftools || return 1
    fi
elif [[ ! -f "${DIR_TMP}/${LIBUNWIND_LINKFILE}" ]] || [[ ! -f "${DIR_TMP}/${GPERFTOOL_LINKFILE}" ]]; then
    if [[ "$GPERFTOOLS_SOURCEINSTALL" = [yY] ]]; then
        gperftools || return 1
    fi
fi

if [[ "$NGINX_OPENRESTY" = [yY] ]]; then
    # nginx upgrade routine needs to know directory names for specific nginx
    # modules to know if they exist

    cecho "Check for openresty modules" $boldyellow    
    # if the tar.gz files don't exist first the tar test directory variables can not be populated
    if [[ ! -f "${DIR_TMP}/${NGX_MEMCLINKFILE}" || "$(tar -tzf ${DIR_TMP}/${NGX_MEMCLINKFILE} >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ ! -f "${DIR_TMP}/${NGX_SRCACHELINKFILE}" || "$(tar -tzf ${DIR_TMP}/${NGX_SRCACHELINKFILE} >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ ! -f "${DIR_TMP}/${NGX_REDISLINKFILE}" || "$(tar -tzf ${DIR_TMP}/${NGX_REDISLINKFILE} >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ ! -f "${DIR_TMP}/${NGX_ECHOLINKFILE}" || "$(tar -tzf ${DIR_TMP}/${NGX_ECHOLINKFILE} >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ ! -f "${DIR_TMP}/${NGX_SETMISCLINKFILE}" || "$(tar -tzf ${DIR_TMP}/${NGX_SETMISCLINKFILE} >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ ! -f "${DIR_TMP}/${NGX_DEVELKITLINKFILE}" || "$(tar -tzf ${DIR_TMP}/${NGX_DEVELKITLINKFILE} >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
        openrestytarball || return 1
    fi 
    
    MEMCDIR=$(tar -tzf "$DIR_TMP/${NGX_MEMCLINKFILE}" | head -1 | cut -f1 -d"/")
    SRCACHEDIR=$(tar -tzf "$DIR_TMP/${NGX_SRCACHELINKFILE}" | head -1 | cut -f1 -d"/")
    SETMISCDIR=$(tar -tzf "$DIR_TMP/${NGX_SETMISCLINKFILE}" | head -1 | cut -f1 -d"/")
    DEVELKITDIR=$(tar -tzf "$DIR_TMP/${NGX_DEVELKITLINKFILE}" | head -1 | cut -f1 -d"/")
    ECHODIR=$(tar -tzf "$DIR_TMP/${NGX_ECHOLINKFILE}" | head -1 | cut -f1 -d"/")
    REDISDIR=$(tar -tzf "$DIR_TMP/${NGX_REDISLINKFILE}" | head -1 | cut -f1 -d"/")

    if [[ ! -f "${DIR_TMP}/${NGX_MEMCLINKFILE}" || ! -f "${DIR_TMP}/${NGX_SRCACHELINKFILE}"|| ! -f "${DIR_TMP}/${NGX_REDISLINKFILE}" || ! -f "${DIR_TMP}/${NGX_ECHOLINKFILE}" || ! -f "${DIR_TMP}/${NGX_SETMISCLINKFILE}" || ! -f "${DIR_TMP}/${NGX_DEVELKITLINKFILE}" ]] || [[ ! -d "${DIR_TMP}/${MEMCDIR}" || ! -d "${DIR_TMP}/${SRCACHEDIR}"|| ! -d "${DIR_TMP}/${REDISDIR}" || ! -d "${DIR_TMP}/${ECHODIR}" || ! -d "${DIR_TMP}/${SETMISCDIR}" || ! -d "${DIR_TMP}/${DEVELKITDIR}" ]]; then
        openrestytarball || return 1
    fi

    # ORESTY_LUANGINX=y|n
    if [[ "$ORESTY_LUANGINX" = [yY] ]]; then
        if [[ ! -f "${DIR_TMP}/${NGX_LUANGINXLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAMEMCACHEDLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAMYSQLLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAREDISLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUADNSLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAUPLOADLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAWEBSOCKETLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUALOCKLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUASTRINGLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAREDISPARSERLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAUPSTREAMCHECKLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUALRUCACHELINKFILE}"  || ! -f "${DIR_TMP}/${NGX_LUARESTYCORELINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAUPSTREAMLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUASTREAMLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUALOGGERSOCKETLINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUACOOKIELINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUAUPSTREAMCACHELINKFILE}" || ! -f "${DIR_TMP}/${NGX_LUACJSONLINKFILE}" ]] || [[ ! -d "${DIR_TMP}/${NGX_LUANGINXDIR}" || ! -d "${DIR_TMP}/${NGX_LUAMEMCACHEDDIR}" || ! -d "${DIR_TMP}/${NGX_LUAMYSQLDIR}" || ! -d "${DIR_TMP}/${NGX_LUAREDISDIR}" || ! -d "${DIR_TMP}/${NGX_LUADNSDIR}" || ! -d "${DIR_TMP}/${NGX_LUAUPLOADDIR}" || ! -d "${DIR_TMP}/${NGX_LUAWEBSOCKETDIR}" || ! -d "${DIR_TMP}/${NGX_LUALOCKDIR}" || ! -d "${DIR_TMP}/${NGX_LUASTRINGDIR}" || ! -d "${DIR_TMP}/${NGX_LUAREDISPARSERDIR}" || ! -d "${DIR_TMP}/${NGX_LUAUPSTREAMCHECKDIR}" || ! -d "${DIR_TMP}/${NGX_LUALRUCACHEDIR}"  || ! -d "${DIR_TMP}/${NGX_LUARESTYCOREDIR}" || ! -d "${DIR_TMP}/${NGX_LUAUPSTREAMDIR}" || ! -d "${DIR_TMP}/${NGX_LUALOGGERSOCKETDIR}" || ! -d "${DIR_TMP}/${NGX_LUACOOKIEDIR}" || ! -d "${DIR_TMP}/${NGX_LUAUPSTREAMCACHEDIR}" || ! -d "${DIR_TMP}/${NGX_LUACJSONDIR}" ]]; then            

            openrestytarball || return 1
        fi
    fi
fi

if [[ "$NGINX_PAGESPEEDGITMASTER" = [yY] ]]; then
    # if option to download official github based master ngx_pagespeed
    # remove old version downloaded & download master tarball instead
    cd "$DIR_TMP"
    rm -rf release-${NGXPGSPEED_VER}*
    nginxpgspeedtarball || return 1
fi

}

clear_ps() {
    if [ -d /var/ngx_pagespeed_cache ]; then
        rm -rf /var/ngx_pagespeed_cache/*
    fi
}

nginx_master_ready() {
    local pid="$1"
    [[ "$pid" =~ ^[1-9][0-9]*$ && "$pid" -gt 1 ]] || return 1
    kill -0 "$pid" 2>/dev/null || return 1
    ps -p "$pid" -o args= | grep -Eq '^(nginx|angie): master' || return 1
    # one -o per column: procps before 3.3.15 (EL6/EL7) reads "ppid=,args=" as one column
    ps -eo ppid= -o args= | awk -v pid="$pid" '$1 == pid && $2 ~ /^(nginx|angie):$/ && $3 == "worker" && $4 == "process" && $0 !~ /worker process is shutting down/ { ready=1 } END { exit !ready }'
}

function funct_nginxupgrade {
    local status previous_trap
    nginx_upgrade_stage=prepare nginx_upgrade_reported=n nginx_maintenance_active=n
    nginx_snapshot_ready=n nginx_old_pid= nginx_winch_sent=n
    # helpers that abort with exit still get the report and restore
    previous_trap=$(trap -p EXIT)
    trap 'nginx_upgrade_failed $?' EXIT
    nginx_upgrade_main "$@"
    status=$?
    eval "${previous_trap:-trap - EXIT}"
    [[ "$status" -eq 0 ]] || nginx_upgrade_failed "$status"
    return "$status"
}

function nginx_upgrade_main {
    CLI_NGINX_VER=$1
    # if [ ! -f /usr/local/bin/pcretest ]; then
    #     wgetver_check
    # fi

cecho "**********************************************************************" $boldyellow
cecho "* Nginx Update script - Included in Centmin Extras" $boldgreen
cecho "* Version: $SCRIPT_VERSION - Date: $SCRIPT_DATE - $COPYRIGHT" $boldgreen
cecho "**********************************************************************" $boldyellow
echo " "
cecho "This software comes with no warranty of any kind. You are free to use" $boldyellow
cecho "it for both personal and commercial use as licensed under the GPL." $boldyellow
echo " "
if [ -f /usr/local/lib/libz.so ]; then
    echo "Upgrade Note:"
    echo "This nginx recompile involves zlib changes which have one time"
    echo "service restarts including MariaDB MySQL restart to switch"
    echo "from custom zlib shared library back to system zlib library"
    echo "for services other than Nginx. Nginx will use custom zlib"
    echo "by itself while all other services will revert back to system"
    echo "zlib shared library"
fi
echo
if [[ "$UALL" = 'y' || "$CLI_NGINX_VER" ]]; then 
    nukey=y
else
    read -ep "Nginx Upgrade - Would you like to continue? [y/n] " nukey
fi

if [[ "$nukey" = [nN] ]];
then
    exit 0
fi

# DIR_TMP="/svr-setup"
if [ ! -d "$DIR_TMP" ]; then
mkdir "$DIR_TMP"
fi

funct_mktempfile
perl_ipc_cmd_install || return 1

# only run for CentOS 6.x
if [[ "$CENTOS_SIX" = '6' ]]; then
if [ ! -f /etc/init.d/nginx ]; then
    cp $CUR_DIR/init/nginx /etc/init.d/nginx
    chmod +x /etc/init.d/nginx
    chkconfig --levels 235 nginx on
fi
fi # CENTOS_SIX = 6

if [[ "$UALL" = 'y' ]]; then
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
        ngver=$FREENGINX_VERSION
    elif [[ "$NGINX_INSTALL" = [yY] ]]; then
        ngver=$NGINX_VERSION
    fi
    recompileopenssl='n'
elif [[ "$CLI_NGINX_VER" ]]; then 
    ngver=$CLI_NGINX_VER
    service nginx reload >/dev/null 2>&1

    # if user forgets to type in nginx version and hits
    # enter, ngxver will be empty so should fall back to
    # the nginx version defined by NGINX_VERSION variable
    if [ -z "$ngver" ]; then
        if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
            LASTEST_NGINXVERS=$(curl -${ipv_forceopt}sL https://freenginx.org/en/download.html 2>&1 | grep -Eo "freenginx-[0-9.]+\.tar[.a-z]*" | awk -F "freenginx-" '/.tar.gz$/ {print $2}' | sed -e 's|.tar.gz||g' | head -n 1 2>&1)
            ngver="$LASTEST_NGINXVERS"
        elif [[ "$NGINX_INSTALL" = [yY] ]]; then
            LASTEST_NGINXVERS=$(curl -${ipv_forceopt}sL https://nginx.org/en/download.html 2>&1 | grep -Eo "nginx-[0-9.]+\.tar[.a-z]*" | awk -F "nginx-" '/.tar.gz$/ {print $2}' | sed -e 's|.tar.gz||g' | head -n 1 2>&1)
            ngver="$LASTEST_NGINXVERS"
        fi
    fi

    # auto check if static compiled Nginx openssl version matches
    # the one defined in centmin.sh OPENSSL_VERSION variable
    # if doesn't match then auto recompile the statically set
    # OPENSSL_VERSION
    AUTOOPENSSLCHECK=$(nginx -V 2>&1 | grep -Eo "$OPENSSL_VERSION")
    if [[ "$ngver" = 'quic' ]] || [[ "$NGINX_QUIC_SUPPORT" = [yY] && "$DETECT_NGXVER" -ge '1025000' ]]; then
        recompileopenssl='y'
    elif [[ "$AUTOOPENSSLCHECK" ]]; then
        recompileopenssl='y'
    else
        recompileopenssl='y'
    fi
    echo ""
    checkgeoip
else
    echo
    echo "Current Nginx Version: $(nginx -v 2>&1 | awk -F "/" '{print $2}' | head -n1)"
    echo
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
        read -ep "Install which version of Nginx? (version i.e. type $FREENGINX_VERSION): " ngver
    elif [[ "$NGINX_INSTALL" = [yY] ]]; then
        read -ep "Install which version of Nginx? (version i.e. type $NGINX_VERSION): " ngver
    fi
    echo
    read -ep "Do you still want to continue? [y/n] " ngx_stillcont
    echo
    if [[ "$ngx_stillcont" = [nN] ]];then
        exit 0
    fi
    ngver_branch=$(echo $ngver | cut -d . -f1,2 | sed -e 's|\.|00|g')
    if [[ "$ngver_branch" -ge '10023' ]] || [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        NGINX_PAGESPEED='n'
        NGXDYNAMIC_NGXPAGESPEED='n'
    fi
    if [[ "$NGINX_ONETWOTHREE_COMPAT" != [yY] ]] && [[ "$ngver" = '1.23.0' || "$ngver" = '1.23.1' || "$ngver" = '1.23.2' || "$ngver" = '1.23.3' || "$ngver" = '1.23.4' || "$ngver" = '1.23.5' ]]; then
        echo "Note: As at June 22, 2022 Nginx 1.23.0 is incompatible with several"
        echo "Centmin Mod Nginx modules like srcache-nginx-module & redis nginx module"
        echo "until then, you can stick with 1.21.6."
        echo
        return 1
    fi
    if [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
      OPENSSL_SYSTEM_USE='n'
    fi

    service nginx reload >/dev/null 2>&1

    # if user forgets to type in nginx version and hits
    # enter, ngxver will be empty so should fall back to
    # the nginx version defined by NGINX_VERSION variable
    if [ -z "$ngver" ]; then
        if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
            LASTEST_NGINXVERS=$(curl -${ipv_forceopt}sL https://freenginx.org/en/download.html 2>&1 | grep -Eo "freenginx-[0-9.]+\.tar[.a-z]*" | awk -F "freenginx-" '/.tar.gz$/ {print $2}' | sed -e 's|.tar.gz||g' | head -n 1 2>&1)
            ngver="$LASTEST_NGINXVERS"
        elif [[ "$NGINX_INSTALL" = [yY] ]]; then
            LASTEST_NGINXVERS=$(curl -${ipv_forceopt}sL https://nginx.org/en/download.html 2>&1 | grep -Eo "nginx-[0-9.]+\.tar[.a-z]*" | awk -F "nginx-" '/.tar.gz$/ {print $2}' | sed -e 's|.tar.gz||g' | head -n 1 2>&1)
            ngver="$LASTEST_NGINXVERS"
        fi
    fi

    # auto check if static compiled Nginx openssl version matches
    # the one defined in centmin.sh OPENSSL_VERSION variable
    # if doesn't match then auto recompile the statically set
    # OPENSSL_VERSION
    AUTOOPENSSLCHECK=$(nginx -V 2>&1 | grep -Eo "$OPENSSL_VERSION")
    if [[ "$AUTOOPENSSLCHECK" ]]; then
        recompileopenssl='y'
    else
        recompileopenssl='y'
    fi
    echo ""
    checkgeoip
fi # UALL

if [[ ! "$ngver" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && "$ngver" != 'angie' && "$ngver" != 'master' && "$ngver" != 'master-google' && "$ngver" != 'quic' ]]; then
    echo "ERROR: Invalid or unavailable Nginx version: $ngver" >&2
    return 1
fi

## grab newer custom written htpasswd.sh as well
gethtpasswdsh

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Nginx Auto Backup Conf Directories"
    fi

# Backup Nginx CONF
if [ "$NGINXBACKUP" == 'y' ]; then
  nginxbackup || return 1
fi

nginx_upgrade_snapshot || { echo "ERROR: could not snapshot the current nginx build before changing its config." >&2; return 1; }
nginx_upgrade_stage=configure
checkmap

# Backup ngx_pagespeed pagespeed.conf
if [[ "$NGINX_PAGESPEED" = [yY] ]]; then
  if [[ -f /usr/local/nginx/conf/pagespeed.conf ]]; then
    pagespeedbackup
  fi
fi

# tasks for updated ngx_pagespeed module parity
pagespeeduptasks

    echo "*************************************************"
    cecho "* Updating nginx" $boldgreen
    echo "*************************************************"

    cd "$DIR_TMP"

    # nginx Modules / Prerequisites
  cecho "Installing nginx Modules / Prerequisites..." $boldgreen

checknginxmodules || return 1
nginx_dependency_compiler || return 1
{
nginxzlib_install
} 2>&1 | tee "${CENTMINLOGDIR}/nginx-upgrade-zlib_${DT}.log"
[[ "${PIPESTATUS[*]}" = "0 0" ]] || return 1
install_gperftools

# echo ""
# read -ep "Do you want to recompile OpenSSL ? Only needed if you updated OpenSSL version in centmin.sh [y/n]: " recompileopenssl 
# echo ""

if [[ "$recompileopenssl" = [yY] || "$LIBRESSL_SWITCH" = [yY] || "$BORINGSSL_SWITCH" = [yY] ]] && [[ "$OPENSSL_SYSTEM_USE" != [yY] ]]; then
    installopenssl || return 1
elif [[ "$recompileopenssl" = [yY] || "$LIBRESSL_SWITCH" = [yY] || "$BORINGSSL_SWITCH" = [yY] ]] && [[ "$OPENSSL_SYSTEM_USE" = [yY] ]]; then
    installopenssl || return 1
elif [[ "$OPENSSL_SYSTEM_USE" = [nN] ]]; then
    installopenssl || return 1
fi # recompileopenssl

if [[ "$PCRE_SOURCEINSTALL" = [yY] ]]; 
then
    echo "*************************************************"
    cecho "* Source Install PCRE" $boldgreen
    echo "*************************************************"

    # Install PCRE
    cd "$DIR_TMP"

    echo "Compiling PCRE..."
    if [ -s "pcre-${PCRE_VERSION}.tar.gz" ]; then
        cecho "pcre ${PCRE_VERSION} Archive found, skipping download..." $boldgreen
    else
        download_cmd "${PCRE_SOURCELINK}" $WGETRETRY
    fi

    tar "xvzf pcre-${PCRE_VERSION}.tar.gz"
    cd "pcre-${PCRE_VERSION}"
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        make clean
    fi
    ./configure
    make${MAKETHREADS}
    make install

fi

pcredir_check ngxupgrade || return 1

    if [[ -f "$(which figlet)" && "$ORESTY_LUANGINX" = [yY] ]]; then
        figlet -ckf standard "luajit install"
    fi

luajitinstall || return 1

funct_nginxmodules || return 1

check_requestscheme

    # Install nginx
    cd "$DIR_TMP"

    CUR_NGINXVER=$(nginx -v 2>&1 | awk -F '\\/' '{print $2}' |sed -e 's|\.|0|g' | head -n1)
    CUR_NGINXUPGRADEVER=$(echo "$ngver" |sed -e 's|\.|0|g' | head -n1)    

if [[ "$NGINXPATCH" = [nN] || "$NGINX_HTTP2" = [nN] || "$NGINX_DYNAMICTLS" = [nN] ]]; then
    # if centmin.sh option NGINXPATCH=n then disable patches by 
    # wiping the nginx downloaded source and redownloading a fresh copy
    rm -rf nginx-${ngver}*
fi

if [[ "$NGINX_SPDYPATCHED" = [nN] && "$(grep 'ngx_http_spdy_filter' $DIR_TMP/nginx-${ngver}/auto/modules)" ]]; then
    # if centmin.sh option NGINX_SPDYPATCHED=n then disable patches by 
    # wiping the nginx downloaded source and redownloading a fresh copy
    rm -rf nginx-${ngver}*
fi

# if [[ "$(nginx -V 2>&1 | grep -Eo 'with-http_v2_module')" = 'with-http_v2_module' ]]; then
#     # if existing Nginx server is detected to have HTTP/2 patch compiled, then
#     # wipe nginx download source and redownload a fresh copy to ensure you're
#     # patching with latest patch http://nginx.org/patches/http2/ available
#     rm -rf nginx-${ngver}*
# fi

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Compile Nginx"
    fi

    echo "Compiling nginx..."
    if [[ "$ngver" = 'angie' ]]; then
        rm -rf nginx-angie*
        git clone https://github.com/webserver-llc/angie nginx-angie || return 1
        pushd nginx-angie || return 1
        git checkout "$NGINX_ANGIE_VERSION" || return 1
        DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-angie/src/core/nginx.h")
        popd
        angie_console_setup
        # mv nginx-angie/auto/configure nginx-master/configure
    fi
    if [[ "$ngver" = 'master' ]]; then
        rm -rf nginx-${ngver}*
        git clone --depth=1 https://github.com/nginx/nginx nginx-master || return 1
        mv nginx-master/auto/configure nginx-master/configure || return 1
    fi
    if [[ "$ngver" = 'quic' ]]; then
        rm -rf nginx-${ngver}*
        # mercurial_check
        # hg clone -b quic https://hg.nginx.org/nginx-quic nginx-quic
        git clone --depth=1 https://github.com/nginx/nginx/ nginx-quic || return 1
        mv nginx-quic/auto/configure nginx-quic/configure || return 1
    fi
    if [[ "$ngver" = 'master-google' ]]; then
        rm -rf nginx-${ngver}*
        git clone --depth=1 https://nginx.googlesource.com/nginx nginx-master-google || return 1
        mv nginx-master-google/auto/configure nginx-master-google/configure || return 1
    fi
    local nginx_source="nginx-${ngver}" nginx_source_url="https://nginx.org/download/nginx-${ngver}.tar.gz"
    if [[ "$FREENGINX_INSTALL" = [yY] && "$ngver" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
        nginx_source="freenginx-${ngver}"
        nginx_source_url="https://freenginx.org/download/${nginx_source}.tar.gz"
    fi
    if [[ "$ngver" = 'angie' || "$ngver" = 'master' || "$ngver" = 'master-google' || "$ngver" = 'quic' ]] || tar -tzf "${nginx_source}.tar.gz" >/dev/null 2>&1; then
        cecho "nginx ${ngver} download found, skipping download..." $boldgreen
    else
        rm -f "${nginx_source}.tar.gz"
        download_cmd "$nginx_source_url" $WGETRETRY
        NGINXDOWNLOAD_CHECK=$?
        if [[ "$NGINXDOWNLOAD_CHECK" != '0' ]] || ! tar -tzf "${nginx_source}.tar.gz" >/dev/null 2>&1; then
            wget "$nginx_source_url" -O "${nginx_source}.tar.gz" --tries=3
            NGINXDOWNLOAD_CHECK=$?
            if [[ "$NGINXDOWNLOAD_CHECK" != '0' ]] || ! tar -tzf "${nginx_source}.tar.gz" >/dev/null 2>&1; then
                if command -v figlet >/dev/null 2>&1; then
                    figlet -ckf standard "Nginx Failed Download"
                fi
                echo
                echo "!! Nginx Failed Download !!"
                echo "try again by running centmin.sh menu option 4"
                echo "make sure you type the correct nginx version"
                echo "report errors on the forums at community.centminmod.com/forums/8/"
                echo "with info asked at community.centminmod.com/threads/17778/"
                echo "ensure you're using latest code by running command: cmupdate"
                echo "and retrying centmin.sh menu option 4 first"
            echo
            free -m
            echo
            df -hT
            echo
            echo "CPU: $(awk -F ': ' '/^model name/ {print $2}' /proc/cpuinfo | head -n1) ($(grep -c "processor" /proc/cpuinfo))"
            echo
            echo "version increment history"
            tail -5 /etc/centminmod-versionlog
            if [ -d "${SCRIPT_DIR}/.git" ]; then
                echo
                echo "last Centmin Mod local git commit entry"
                pushd "${SCRIPT_DIR}"
                git log --numstat --pretty="%n%h %an %aD %n%s" --shortstat -1
                popd
            fi
                echo
                rm -f "${nginx_source}.tar.gz"
                return 1
            fi
        fi
    fi

    if [[ "$ngver" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
        tar xvfz "${nginx_source}.tar.gz"
        NGINXTAREXTRACT_CHECK=$?
        if [[ "$NGINXTAREXTRACT_CHECK" != '0' ]]; then
            if command -v figlet >/dev/null 2>&1; then
                if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
                    figlet -ckf standard "FreeNginx Tarball Extraction Failed"
                else
                    figlet -ckf standard "Nginx Tarball Extraction Failed"
                fi
            fi
            echo
            echo "!! Nginx Tarball Extraction Failed !!"
            echo "try again by running centmin.sh menu option 4"
            echo "make sure you type the correct nginx version"
            echo "report errors on the forums at community.centminmod.com/forums/8/"
            echo "with info asked at community.centminmod.com/threads/17778/"
            echo "ensure you're using latest code by running command: cmupdate"
            echo "and retrying centmin.sh menu option 4 first"
            echo
            free -m
            echo
            df -hT
            echo
            echo "CPU: $(awk -F ': ' '/^model name/ {print $2}' /proc/cpuinfo | head -n1) ($(grep -c "processor" /proc/cpuinfo))"
            echo
            echo
            echo "version increment history"
            tail -5 /etc/centminmod-versionlog
            if [ -d "${SCRIPT_DIR}/.git" ]; then
                echo
                echo "last Centmin Mod local git commit entry"
                pushd "${SCRIPT_DIR}"
                git log --numstat --pretty="%n%h %an %aD %n%s" --shortstat -1
                popd
            fi
    
            rm -f "${nginx_source}.tar.gz"
            return 1
        fi
    fi
    cd "$nginx_source" || return 1
    if [[ "$INITIALINSTALL" != [yY] ]]; then
        make clean
    fi

# set_intelflags

if [[ "$NGINXPATCH" = [yY] ]]; then
    echo "*************************************************"
    cecho "Nginx Patch Time - $NGINXPATCH_DELAY seconds delay" $boldgreen
    cecho "to allow you to patch files" $boldgreen
    echo "*************************************************"
    patchnginx || return 1
fi

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Nginx Configure"
    fi

if [[ "$TIME_NGINX" = [yY] ]]; then
    # Keep compiler PATH/LD_LIBRARY_PATH and configure results in this shell.
    funct_nginxconfigure > >(awk '{ print strftime("%Y-%m-%d %H:%M:%S"), $0; fflush(); }') 2>&1
    NGX_CONFIGURE_ERR=$?
else
    funct_nginxconfigure
    NGX_CONFIGURE_ERR=$?
fi

################
# error check

  # NGX_CONFIGURE_ERR=$?
  if [ "$NGX_CONFIGURE_ERR" != 0 ]; then
      echo -e "\n`date`\nError: $NGX_CONFIGURE_ERR, Nginx configure failed\n"
        echo "report errors on the forums at community.centminmod.com/forums/8/"
        echo "with info asked at community.centminmod.com/threads/17778/"
        echo "ensure you're using latest code by running command: cmupdate"
        echo "and retrying centmin.sh menu option 4 first"
        echo
        free -mlt
        echo
        df -hT
        echo
        echo "CPU: $(awk -F ': ' '/^model name/ {print $2}' /proc/cpuinfo | head -n1) ($(grep -c "processor" /proc/cpuinfo))"
        echo
        echo "PCRE/PCRE2 Settings"
        echo "NGINX_PCRE=$NGINX_PCRE"
        echo "NGINX_PCRE_TWO=$NGINX_PCRE_TWO"
        echo "DROPBOX_SEND=$DROPBOX_SEND"
        echo "RCLONE_ENABLE=$RCLONE_ENABLE"
        echo "ORESTY_LUANGINX=$ORESTY_LUANGINX"
        echo "NGINX_MODSECURITY=$NGINX_MODSECURITY"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGXEXTRA_LDGOLDCCOPT=$NGXEXTRA_LDGOLDCCOPT"
        echo "NGINX_KTLS=$NGINX_KTLS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo
        echo "ls -lAhrt /usr/local/lib | grep -E 'libpcre.so|libpcre2-8.so'"
        ls -lAhrt /usr/local/lib | grep -E 'libpcre.so|libpcre2-8.so'
        echo
        echo "ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'"
        ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'
        if [[ "$NGINX_PCRE" = [yY] && -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre-nginx_install.log" ]]; then
            echo
            echo "pcre install log: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre-nginx_install.log"
            ls -lAh "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre-nginx_install.log"
        else
            echo "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre-nginx_install.log not found"
        fi
        if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre2_install.log" ]]; then
            echo
            echo "pcre2 install log: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre2_install.log"
            ls -lAh "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre2_install.log"
        else
            echo
            echo "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre2_install.log not found"
        fi
        if [ -f objs/autoconf.err ]; then
            cat objs/autoconf.err > "${CENTMINLOGDIR}/nginx-configure_autoconf.err.${DT}.log"
        fi
        echo
        echo "version increment history"
        tail -5 /etc/centminmod-versionlog
        if [ -d "${SCRIPT_DIR}/.git" ]; then
            echo
            echo "last Centmin Mod local git commit entry"
            pushd "${SCRIPT_DIR}"
            git log --numstat --pretty="%n%h %an %aD %n%s" --shortstat -1
            popd
        fi
        echo
        echo "log files saved at ${CENTMINLOGDIR}"
        ls -lAhrt "${CENTMINLOGDIR}" | grep $DT
        if [[ "$DROPBOX_SEND" = [yY] ]]; then
            echo
            echo "dropbox_generate $DT"
            dropbox_generate "$DT" configure-error
        fi
        exit "$NGX_CONFIGURE_ERR"
  else
      echo -e "\n`date`\nSuccess: Nginx configure ok\n"
  fi

# error check
################

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Nginx Make"
    fi

    # detect OpenSSL 1.1.0 for make -jXX support
    DETECTOPENSSL_ONEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2)
    DETECTOPENSSL_ONEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-3 | grep -o 1.1.1)

    if [[ "$BORINGSSL_SWITCH" = [yY] ]]; then
      touch ${BORINGSSL_DIR}/boringssl/.openssl/include/openssl/ssl.h
      ls -lah ${BORINGSSL_DIR}/boringssl/.openssl/include/openssl/ssl.h
    fi
    ngx_make_starttime=$(TZ=UTC date +%s.%N)
    if [[ "$LIBRESSL_SWITCH" = [yY] ]]; then
        time make${MAKETHREADS}
    else
        if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' || "$OPENSSL_VERSION" = 3.* || "$OPENSSL_VERSION" = 4.0.* ]]; then
            time make${MAKETHREADS}
        else
            time make
        fi
    fi
    
    ERR=$?
    ngx_make_endtime=$(TZ=UTC date +%s.%N)
    ngx_make_time=$(echo "scale=2;$ngx_make_endtime - $ngx_make_starttime"|bc )
    sar_call

    if [[ "$STRIPNGINX" = [yY] && "$NGINX_DEBUG" != [yY] ]]; then
        if [ -f objs/nginx ]; then
            echo
            echo "strip nginx binary..."
            \cp -af objs/nginx objs/nginx.b4strip
            if [[ "$NGX_LDMOLD" = [yY] ]]; then
                echo
                echo 'readelf -p .comment objs/nginx.b4strip'
                readelf -p .comment objs/nginx.b4strip
                echo
            else
                echo
                echo 'readelf -p .comment objs/nginx.b4strip'
                readelf -p .comment objs/nginx.b4strip
                echo
            fi
            ls -lah objs/nginx
            strip -s objs/nginx
            ls -lah objs/nginx
            echo
        fi
    fi

################
# error check

  if [ $ERR != 0 ]; then
      echo -e "\n`date`\nError: $ERR, Nginx make failed\n"
        echo "report errors on the forums at community.centminmod.com/forums/8/"
        echo "with info asked at community.centminmod.com/threads/17778/"
        echo "ensure you're using latest code by running command: cmupdate"
        echo "and retrying centmin.sh menu option 4 first"
        echo
        free -mlt
        echo
        df -hT
        echo
        echo "CPU: $(awk -F ': ' '/^model name/ {print $2}' /proc/cpuinfo | head -n1) ($(grep -c "processor" /proc/cpuinfo))"
        echo
        echo "PCRE/PCRE2 Settings"
        echo "NGINX_PCRE=$NGINX_PCRE"
        echo "NGINX_PCRE_TWO=$NGINX_PCRE_TWO"
        echo "DROPBOX_SEND=$DROPBOX_SEND"
        echo "RCLONE_ENABLE=$RCLONE_ENABLE"
        echo "ORESTY_LUANGINX=$ORESTY_LUANGINX"
        echo "NGINX_MODSECURITY=$NGINX_MODSECURITY"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGXEXTRA_LDGOLDCCOPT=$NGXEXTRA_LDGOLDCCOPT"
        echo "NGINX_KTLS=$NGINX_KTLS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo
        echo "ls -lAhrt /usr/local/lib | grep -E 'libpcre.so|libpcre2-8.so'"
        ls -lAhrt /usr/local/lib | grep -E 'libpcre.so|libpcre2-8.so'
        echo
        echo "ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'"
        ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'
        if [[ "$NGINX_PCRE" = [yY] && -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre-nginx_install.log" ]]; then
            echo
            echo "pcre install log: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre-nginx_install.log"
            ls -lAh "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre-nginx_install.log"
        else
            echo "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre-nginx_install.log not found"
        fi
        if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre2_install.log" ]]; then
            echo
            echo "pcre2 install log: ${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre2_install.log"
            ls -lAh "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre2_install.log"
        else
            echo
            echo "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_pcre2_install.log not found"
        fi
        if [ -f objs/autoconf.err ]; then
            cat objs/autoconf.err > "${CENTMINLOGDIR}/nginx-make_autoconf.err.${DT}.log"
        fi
        echo
        echo
        echo "version increment history"
        tail -5 /etc/centminmod-versionlog
        if [ -d "${SCRIPT_DIR}/.git" ]; then
            echo
            echo "last Centmin Mod local git commit entry"
            pushd "${SCRIPT_DIR}"
            git log --numstat --pretty="%n%h %an %aD %n%s" --shortstat -1
            popd
        fi
        echo
        echo "log files saved at ${CENTMINLOGDIR}"
        ls -lAhrt "${CENTMINLOGDIR}" | grep $DT
        if [[ "$DROPBOX_SEND" = [yY] ]]; then
            echo
            echo "dropbox_generate $DT"
            dropbox_generate "$DT" make-error
        fi
      exit 1
  else
     echo -e "\n`date`\nSuccess: Nginx make ok\n"
  fi

# error check
################

        if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
            systemctl daemon-reload
        fi

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Nginx Make Install"
    fi

    if [[ "$FPM_NGINX_INSTALLDIR_ENABLE" = [yY] ]]; then
      [[ "$FPM_NGINX_INSTALLDIR" = /* && ! "$FPM_NGINX_INSTALLDIR" =~ ^/+$ ]] || return 1
      rm -rf -- "$FPM_NGINX_INSTALLDIR" || return $?
      mkdir -p -- "$FPM_NGINX_INSTALLDIR" || return $?
      echo "time make install DESTDIR=$FPM_NGINX_INSTALLDIR"
      time make install DESTDIR="$FPM_NGINX_INSTALLDIR"
      FPM_NGINX_INSTALLDIR_ERR=$?
      if [[ "$FPM_NGINX_INSTALLDIR_ERR" -ne 0 ]]; then
        echo "ERROR: Nginx staged installation failed ($FPM_NGINX_INSTALLDIR_ERR)." >&2
        return "$FPM_NGINX_INSTALLDIR_ERR"
      fi
    fi

    # Maintenance is delayed until the build succeeds; sitestatus uses reload.
    nginx_maintenance_on || return 1
    local old_nginx_pid new_nginx_pid nginx_deadline
    if [[ "$NGINX_ZERODT" = [yY] ]]; then
        old_nginx_pid=$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null)
        if ! nginx_master_ready "$old_nginx_pid" || [[ -e /usr/local/nginx/logs/nginx.pid.oldbin ]]; then
            echo "ERROR: Nginx live upgrade needs a working master and no existing .oldbin PID file." >&2
            nginx_maintenance_off
            return 1
        fi
        nginx_old_pid=$old_nginx_pid
    fi
    nginx_upgrade_stage=install
    time make install
    ERR=$?
    sar_call

if [[ "$CLANG" = [yY] ]]; then
    unset CC
    unset CXX
    #unset CCACHE_CPP2
    export CC="ccache /usr/bin/gcc"
    export CXX="ccache /usr/bin/g++"
fi        

# unset_intelflags

################
# error check
    if [ $ERR = 0 ]; then
        detect_tlsonethree
    fi
  if [ $ERR != 0 ]; then
      echo -e "\n`date`\nError: $ERR, Nginx wasn't installed properly\n"
        echo "report errors on the forums at community.centminmod.com/forums/8/"
        echo "with info asked at community.centminmod.com/threads/17778/"
        echo "ensure you're using latest code by running command: cmupdate"
        echo "and retrying centmin.sh menu option 4 first"
        echo
        free -m
        echo
        df -hT
        echo
        echo "CPU: $(awk -F ': ' '/^model name/ {print $2}' /proc/cpuinfo | head -n1) ($(grep -c "processor" /proc/cpuinfo))"
        echo
        echo "version increment history"
        tail -5 /etc/centminmod-versionlog
        if [ -d "${SCRIPT_DIR}/.git" ]; then
            echo
            echo "last Centmin Mod local git commit entry"
            pushd "${SCRIPT_DIR}"
            git log --numstat --pretty="%n%h %an %aD %n%s" --shortstat -1
            popd
        fi

        if [ -f objs/autoconf.err ]; then
            cat objs/autoconf.err > "${CENTMINLOGDIR}/nginx_autoconf.err.${DT}.log"
        fi
        echo
        echo "log files saved at ${CENTMINLOGDIR}"
        ls -lAhrt "${CENTMINLOGDIR}" | grep $DT
      return 1
  else
        if [ -f objs/autoconf.err ]; then
            cat objs/autoconf.err > "${CENTMINLOGDIR}/nginx_autoconf.err.${DT}.log"
        fi
      # EL9 post-quantum line (NGINX_PQ_GROUPS); before the user hook, so a
      # failed removal takes the install-stage rollback
      nginx_pq_groups_update || return 1
      run_after_nginx_upgrade
      echo -e "\n`date`\nSuccess: Nginx was installed properly\n"

    if [[ "$NGINX_HTTP2" = [yY] && "$NGINX_SPDYPATCHED" = [yY] ]] && [[ "$NGX_VEREVAL" -ge '10907' ]]; then
        # only apply auto vhost changes forNginx HTTP/2 
        # if Nginx version is >= 1.9.3 and <1.9.5 OR >= 1.9.5
        if [[ "$NGX_VEREVAL" -ge '10907' ]]; then
            for v in $(nginx_vhost_files); do echo "$v"; grep -E -n 'ssl spdy|spdy_headers_comp|Alternate-Protocol' $v; echo "---"; sed -i 's|ssl http2|ssl spdy http2|g' $v; sed -i 's|#  spdy_headers_comp|  spdy_headers_comp|g' $v; sed -i 's|#  add_header Alternate-Protocol|  add_header Alternate-Protocol|g' $v; grep -E -n 'ssl http2|spdy_headers_comp|Alternate-Protocol' $v;done
        fi
        if [[ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf && ! -L /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]]; then
            sed -i 's|ssl http2|ssl spdy http2|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
            sed -i 's|#spdy_headers_comp|spdy_headers_comp|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
            sed -i 's|#add_header Alternate-Protocol|add_header Alternate-Protocol|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
    elif [[ "$NGINX_HTTP2" = [yY] ]] && [[ "$NGX_VEREVAL" -ge '10903' ]]; then
        # only apply auto vhost changes forNginx HTTP/2 
        # if Nginx version is >= 1.9.3 and <1.9.5 OR >= 1.9.5
        if [[ "$NGX_VEREVAL" -ge '10903' && "$NGX_VEREVAL" -lt '10905' ]] || [[ "$NGX_VEREVAL" -ge '10905' ]]; then
            for v in $(nginx_vhost_files); do 
                echo "$v"; 
                grep -E -n 'ssl spdy|spdy_headers_comp|Alternate-Protocol' $v; 
                echo "---";
                if [[ "$(grep 'ssl spdy http2' $v)" ]]; then
                    sed -i 's|ssl spdy http2|ssl http2|g' $v; 
                    sed -i 's|  spdy_headers_comp|  #spdy_headers_comp|g' $v; 
                    sed -i 's|  add_header Alternate-Protocol|  #add_header Alternate-Protocol|g' $v; 
                else
                    sed -i 's|ssl spdy|ssl http2|g' $v; 
                    sed -i 's|  spdy_headers_comp|  #spdy_headers_comp|g' $v; 
                    sed -i 's|  add_header Alternate-Protocol|  #add_header Alternate-Protocol|g' $v; 
                fi
                grep -E -n 'ssl http2|spdy_headers_comp|Alternate-Protocol' $v;
            done
        fi
        if [[ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf && ! -L /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]]; then
            sed -i 's|ssl spdy|ssl http2|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
            sed -i 's|spdy_headers_comp|#spdy_headers_comp|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
            sed -i 's|add_header Alternate-Protocol|#add_header Alternate-Protocol|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
    elif [[ "$NGINX_HTTP2" = [nN] || "$NGINX_SPDY" = [yY] ]]; then
        for v in $(nginx_vhost_files); do echo "$v"; grep -E -n 'ssl http2|#spdy_headers_comp|#Alternate-Protocol' $v; grep -E -n 'ssl spdy|spdy_headers_comp' $v; echo "---"; sed -i 's|ssl http2|ssl spdy|g' $v; sed -i 's|  #spdy_headers_comp|  spdy_headers_comp|g' $v; sed -i 's|  #add_header Alternate-Protocol|  add_header Alternate-Protocol|g' $v; grep -E -n 'ssl spdy|spdy_headers_comp|Alternate-Protocol' $v;done
        if [[ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf && ! -L /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]]; then
            sed -i 's|ssl http2|ssl spdy|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
            sed -i 's|#spdy_headers_comp|spdy_headers_comp|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
            sed -i 's|#add_header Alternate-Protocol|add_header Alternate-Protocol|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi  
    fi
    if [[ "$DETECT_NGXVER" -ge '1019007' ]]; then
        # removed in nginx 1.19.7+
        # http://hg.nginx.org/nginx/rev/827202ca1269
        # http://hg.nginx.org/nginx/rev/f790816a0e87
        echo
        echo "remove deprecated HTTP/2 variables in Nginx 1.19.7+"
        echo
        for v in $(nginx_vhost_files); do
            echo "$v";
            grep -E -n 'http2_max_field_size|http2_max_header_size|http2_max_requests' $v;
            echo "---";
            sed -i 's|^  http2_max_field_size|  #http2_max_field_size|g' $v;
            sed -i 's|^  http2_max_header_size|  #http2_max_header_size|g' $v;
            sed -i 's|^  http2_max_requests|  #http2_max_requests|g' $v;
            grep -E -n 'http2_max_field_size|http2_max_header_size|http2_max_requests' $v;
        done
        if [[ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf && ! -L /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]]; then
            sed -i 's|^  http2_max_field_size|  #http2_max_field_size|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
            sed -i 's|^  http2_max_header_size|  #http2_max_header_size|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
            sed -i 's|^  http2_max_requests|  #http2_max_requests|g' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
        echo
    fi
    nginx_deprecate_httptwo_param
    nginx_sslbuffer_default_update
    nginx_wp_fastcgi_keepconn_update
        if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
            systemctl daemon-reload
        fi
        # empty pagespeed cache
        clear_ps

       # zlibsymlink_fix

       /usr/local/sbin/nginx -t || return 1
       nginx_upgrade_stage=swap
       if [[ "$NGINX_ZERODT" = [nN] ]]; then
         service nginx restart || return 1
         nginx_deadline=$((SECONDS + 30))
         until nginx_master_ready "$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null)"; do
           if (( SECONDS >= nginx_deadline )); then
             echo "ERROR: Restarted Nginx has no working master and workers." >&2
             return 1
           fi
           sleep 1
         done
       elif [[ "$NGINX_ZERODT" = [yY] ]]; then
         nginx_master_ready "$old_nginx_pid" || return 1
         kill -USR2 "$old_nginx_pid" || return 1
         # 30s for the new master to start; NGINX_ZERODT_DRAIN_TIMEOUT (default 300s) for old workers to drain
         nginx_deadline=$((SECONDS + 30))
         while :; do
           new_nginx_pid=$(cat /usr/local/nginx/logs/nginx.pid 2>/dev/null)
           if [[ "$new_nginx_pid" != "$old_nginx_pid" && "$(cat /usr/local/nginx/logs/nginx.pid.oldbin 2>/dev/null)" = "$old_nginx_pid" ]] && nginx_master_ready "$new_nginx_pid"; then
             break
           fi
           if (( SECONDS >= nginx_deadline )); then
             echo "ERROR: New Nginx master did not start; old master was not signalled to stop." >&2
             return 1
           fi
           sleep 1
         done
         kill -WINCH "$old_nginx_pid" || return 1
         nginx_winch_sent=y
         nginx_deadline=$((SECONDS + ${NGINX_ZERODT_DRAIN_TIMEOUT:-300}))
         while :; do
           if ! nginx_master_ready "$new_nginx_pid"; then
             echo "ERROR: New Nginx master stopped serving during the live upgrade." >&2
             return 1
           fi
           # the old master already exited: nothing left to drain
           if [[ "$(cat /usr/local/nginx/logs/nginx.pid.oldbin 2>/dev/null)" != "$old_nginx_pid" ]] || ! kill -0 "$old_nginx_pid" 2>/dev/null; then
             break
           fi
           if ! ps -eo ppid= -o args= | awk -v pid="$old_nginx_pid" '$1 == pid && $2 ~ /^(nginx|angie):$/ && $3 == "worker" { found=1 } END { exit !found }'; then
             break
           fi
           if (( SECONDS >= nginx_deadline )); then
             # the new master is serving; QUIT lets old workers finish their requests
             echo "WARNING: Old Nginx workers still busy after ${NGINX_ZERODT_DRAIN_TIMEOUT:-300}s; sending QUIT to the old master." >&2
             break
           fi
           sleep 1
         done
         nginx_master_ready "$new_nginx_pid" || return 1
         if kill -0 "$old_nginx_pid" 2>/dev/null; then
           kill -QUIT "$old_nginx_pid" || return 1
         fi
       fi

        # cecho "Checking OpenSSL version used by Nginx..." $boldyellow
        # SSLIB=$(ldd `which nginx` | grep ssl | awk '{print $3}')
        # OPENSSLVER_CHECK=$(strings $SSLIB | grep "^OpenSSL ")
        # echo $OPENSSLVER_CHECK

        # the new nginx is verified; leave maintenance before reporting and cleanup
        nginx_upgrade_stage=live
        nginx_maintenance_off || return 1

        CBODYCHECK=$(grep 'client_body_in_file_only on' /usr/local/nginx/conf/nginx.conf)
        if [ $CBODYCHECK ]; then
            sed -i 's/client_body_in_file_only on/client_body_in_file_only off/g' /usr/local/nginx/conf/nginx.conf
        fi

        geoinccheck
        geoipphp
        mimefix

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Nginx Cleanup"
    fi

# as nginx-sticky-module-ng nginx module https://github.com/Refinitiv/nginx-sticky-module-ng
# now uses master branch, if enabled via NGINX_STICKY=y always remove existing master tarball and 
# redownload again to get latest
if [[ "$NGINX_STICKY" = [yY] ]]; then
    if [[ -f "$DIR_TMP/${NGX_STICKYLINKFILE}" && "$(echo "$DIR_TMP/${NGX_STICKYLINKFILE}")" != '/svr-setup/' ]]; then
        rm -rf "$DIR_TMP/${NGX_STICKYLINKFILE}"
    fi
    if [[ -d "${DIR_TMP}/${NGX_STICKYDIR}" && "$(echo "${DIR_TMP}/${NGX_STICKYDIR}")" != '/svr-setup/' ]]; then
        rm -rf "${DIR_TMP}/${NGX_STICKYDIR}"
    fi
fi

# clean up /svr-setup downloads directory of older nginx, OpenSSL, LibreSSL
# and PCRE source tarballs/directories
nginx_source_cleanup

# nginx upgrade logs older than 90 days will be gzip compressed to save space 
# & older logs than 120 days deleted
if [ -d "${CENTMINLOGDIR}" ]; then
    find "${CENTMINLOGDIR}" -type f -mtime +90 -name "*_nginx_upgrade.log" -exec gzip -9f {} \;
    # find "${CENTMINLOGDIR}" -type f -mtime +120 \( -name 'patch_opensslpatches_*' -o -name 'patch_patchnginx_*' -o -name "nginx-configure-*" -o -name "centminmod_opensslinstalltime_*" -o -name "nginx_autoconf.err*" \) -print
    find "${CENTMINLOGDIR}" -type f -mtime +120 \( -name 'patch_opensslpatches_*' -o -name 'patch_patchnginx_*' -o -name "nginx-configure-*" -o -name "centminmod_opensslinstalltime_*" -o -name "nginx_autoconf.err*" \) -delete
fi

        if [ -f /usr/local/sbin/nginx ]; then
            echo
            pcre_check_nginx
            echo
            # echo "nginx -V"
            # nginx -V
            # echo
            # nginx -t
        fi
        if [[ "$NGINX_SECURED" = [yY] ]]; then
            echo
            checksec_nginx
            if [ -f /usr/local/bin/checksec ]; then
                echo
                echo "checksec --output json file /usr/local/sbin/nginx  | jq -r"
                checksec --output json file /usr/local/sbin/nginx  | jq -r
                echo
            fi
        fi
        if [[ "$DYNAMIC_SUPPORT" = [yY] ]]; then
            echo
            echo "dynamic modules include file /usr/local/nginx/conf/dynamic-modules.conf"
            ls -lah /usr/local/nginx/conf/dynamic-modules.conf
            echo
            cat /usr/local/nginx/conf/dynamic-modules.conf
            echo
            echo "dynamic module directory at /usr/local/nginx/modules"
            ls -lah /usr/local/nginx/modules
            echo
            echo "backup dynamic modules to /usr/local/nginx/modules.copy"
            mkdir -p /usr/local/nginx/modules.copy
            \cp -af /usr/local/nginx/modules/* /usr/local/nginx/modules.copy
            ls -lah /usr/local/nginx/modules.copy
        fi
        echo
        echo "log files saved at ${CENTMINLOGDIR}"
        ls -lAhrt "${CENTMINLOGDIR}" | grep $DT
        if [[ "$DROPBOX_SEND" = [yY] ]]; then
            echo
            echo "dropbox_generate $DT"
            dropbox_generate "$DT"
        fi
        echo

        echo "*************************************************"
        CHECK_PCLMUL=$(gcc -c -Q -march=native --help=target | grep -E '[enabled]|mtune|march' | grep 'mpclmul' | grep -o enabled)
        if [[ "$CLOUDFLARE_ZLIB" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" != 'sse4_2' || "$CHECK_PCLMUL" != 'enabled' ]]; then
            echo
            cecho "* CLOUDFLARE_ZLIB='y' detected but cpu SSE4.2 or AES-NI support not available" $boldgreen
            cecho "* Fallback to standard zlib support in Nginx due to SSE4.2 not supported" $boldgreen
            echo
        fi
        if [[ "$NGINX_STAPLE_CACHE_OVERRIDE" = [yY] ]]; then
            cecho "* NGINX_STAPLE_CACHE_OVERRIDE='y' detected NGINX_STAPLE_CACHE_TTL='${NGINX_STAPLE_CACHE_TTL}' set" $boldgreen
        fi
        if [ -f "${SCRIPT_DIR}/tools/disable-ocsp.sh" ] && grep -rE "ssl_stapling on|ssl_stapling_verify on" /usr/local/nginx/conf/conf.d/ >/dev/null 2>&1; then
            "${SCRIPT_DIR}/tools/disable-ocsp.sh"
        fi
        cecho "* nginx updated" $boldgreen
        if [[ "$ngver" = 'angie' ]]; then
            cecho "* angie nginx fork build https://github.com/webserver-llc/angie" $boldgreen
        fi
        if [[ "$ngver" = 'master' ]]; then
            cecho "* nginx github master build" $boldgreen
        fi
        if [[ "$ngver" = 'master-google' ]]; then
            cecho "* nginx google fork master build" $boldgreen
        fi
        echo "*************************************************"

    if [[ "$NGINX_NJS" = [yY] && -f "$DIR_TMP/njs/build/njs" ]]; then
        cp -af "$DIR_TMP/njs/build/njs" /usr/local/bin/njs
    fi
    # remove latest Nginx version cache file
    rm -f /var/cache/centminmod/version-check/nginx_version_cache
    echo "nginx upgrade: make time completed in $ngx_make_time seconds"
    echo
    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Nginx Updated"
    fi

  fi

# error check
################

echo " "


}
