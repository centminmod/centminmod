# The only list of PostgreSQL major versions, newest first
PGSQL_KNOWN='19 18 17 16 15 14 13 12 11 10 9.6'

# Major versions with a database cluster on this server, newest first
pgsql_clusters() {
    local v
    for v in $PGSQL_KNOWN; do [[ ! -f "/var/lib/pgsql/$v/data/PG_VERSION" ]] || echo "$v"; done
}

# Major versions whose service is active, newest first
pgsql_running() {
    local v
    for v in $PGSQL_KNOWN; do ! systemctl is-active --quiet "postgresql-$v" || echo "$v"; done
}

# pgsql_run MAJOR PROGRAM [ARGUMENTS]: run a client program as postgres on the server
# of that major. Port and socket come from its postmaster.pid, so another server on
# port 5432 can not answer in its place
pgsql_run() {
    local v=$1 bin=$2 pid
    shift 2
    { mapfile -t pid < "/var/lib/pgsql/$v/data/postmaster.pid"; } 2>/dev/null || return 1
    (cd / && runuser -u postgres -- "/usr/pgsql-$v/bin/$bin" -w -h "${pid[4]}" -p "${pid[3]}" "$@")
}

# pgsql_sql MAJOR SQL [DATABASE]
pgsql_sql() {
    pgsql_run "$1" psql -XAtq -v ON_ERROR_STOP=1 -d "${3:-postgres}" -c "$2"
}

pgsql_pgdg_releasever_fix() {
    # PGDG repo rpm 42.0-69+ builds EL9/EL10 baseurls from
    # $releasever_major.$releasever_minor. Oracle Linux release packages do not
    # provide system-release(releasever_minor), so dnf leaves the minor empty and
    # requests rhel-9.-x86_64 (404). Use $releasever there, as the EL8 repo file
    # does. Distros whose release package provides the minor are left as is.
    local pgdg_repo_file="/etc/yum.repos.d/pgdg-redhat-all.repo"
    if [[ -f "$pgdg_repo_file" ]] && grep -q '\$releasever_major\.\$releasever_minor' "$pgdg_repo_file" && ! rpm -q --whatprovides 'system-release(releasever_minor)' >/dev/null 2>&1; then
        sed -i 's/\$releasever_major\.\$releasever_minor/$releasever/g' "$pgdg_repo_file"
    fi
}

pgsql_repo_setup() {
    local el='' ipv4='' repo=/etc/yum.repos.d/pgdg-redhat-all.repo rpmfile="$DIR_TMP/pgdg-redhat-repo-latest.noarch.rpm" bak
    [[ "$CENTOS_EIGHT" = '8' ]] && el=8
    [[ "$CENTOS_NINE" = '9' ]] && el=9
    [[ "$CENTOS_TEN" = '10' ]] && el=10
    [[ "$el" ]] || { echo "Error: PostgreSQL support needs EL8, EL9 or EL10"; return 1; }
    [[ "$FORCE_IPVFOUR" != [yY] ]] || ipv4=' -4'
    if rpm -q pgdg-redhat-repo >/dev/null 2>&1; then
        # newer repo packages add new major versions
        $YUMDNFBIN -y upgrade pgdg-redhat-repo || echo "Warning: could not check for a newer PGDG repo package"
    else
        rpm --import https://download.postgresql.org/pub/repos/yum/keys/PGDG-RPM-GPG-KEY-RHEL
        wget${ipv4} "https://download.postgresql.org/pub/repos/yum/reporpms/EL-${el}-x86_64/pgdg-redhat-repo-latest.noarch.rpm" -O "$rpmfile" && rpm -Uvh "$rpmfile" || { echo "Error: could not install the PGDG repo package"; return 1; }
    fi
    # rpm parks a new repo file next to an edited one, which hides new major versions
    if [[ -f "$repo.rpmnew" ]] && rpm -V pgdg-redhat-repo | grep -q "$repo"; then
        bak="$repo.bak-$(date +%s)"
        cp -p "$repo" "$bak" && mv -f "$repo.rpmnew" "$repo" && echo "PGDG repo file updated, your old copy is $bak"
    fi
    # AppStream has PostgreSQL packages with other paths and service names. EL8 and EL9
    # ship them as a module, on EL10 only the repo priority keeps them away
    if [[ "$el" = '10' ]]; then
        awk '/^\[/ {n++} /^priority/ {n--} END {exit !n}' "$repo" && sed -i -e '/^priority *=/d' -e '/^\[/a priority=1' "$repo"
    else
        $YUMDNFBIN -y module disable postgresql
    fi
    pgsql_pgdg_releasever_fix
    # PHP builds used to lock the server packages, which also blocks new installs
    ! grep -qsE '^postgresql[0-9]' /etc/dnf/plugins/versionlock.list || php_libs_lock_warn
}

# PHP builds against libpq5-devel (/usr/bin/pg_config), whatever server version runs here.
# With PDOPGSQL_PHPVER set it builds against that major in /usr/pgsql-NN instead
pgsql_client_install() {
    local pkg=libpq5-devel dir=/usr/local/lib/libpq5
    [[ -z "$PDOPGSQL_PHPVER" ]] || pkg="postgresql${PDOPGSQL_PHPVER//./}-devel"
    # the AppStream package has the same files
    ! rpm -q libpq-devel >/dev/null 2>&1 || $YUMDNFBIN -y swap libpq-devel "$pkg"
    rpm -q "$pkg" >/dev/null 2>&1 || $YUMDNFBIN -y install "$pkg" || { echo "Error: could not install $pkg"; return 1; }
    [[ -z "$PDOPGSQL_PHPVER" ]] || return 0
    # server packages put their own libpq first for every program, and PHP 8.4+ does not start
    # with the one of version 16. This folder comes before them and has only the libpq of libpq5
    mkdir -p "$dir" && ln -sfn /usr/lib64/libpq.so.5 "$dir/libpq.so.5" && echo "$dir" > /etc/ld.so.conf.d/00-libpq5.conf && ldconfig
}

# pgsql_server_install MAJOR: new server with its first cluster
pgsql_server_install() {
    local v=$1 d="/var/lib/pgsql/$1/data" opt='--encoding=UTF8 --locale-provider=builtin --locale=C.UTF-8'
    case "$v" in
        16) opt='--data-checksums --encoding=UTF8 --locale=C.UTF-8' ;;
        17) opt+=' --data-checksums' ;;
        18) ;;
        19) [[ "$CENTOS_EIGHT" != '8' ]] || { echo "Error: PostgreSQL 19 is not published for EL8. Use POSTGRESQL_BRANCHVER='18'"; return 1; } ;;
        *) echo "Error: POSTGRESQL_BRANCHVER='$v' is not supported for a new server. Use 16, 17, 18 or 19"; return 1 ;;
    esac
    $YUMDNFBIN -y install "postgresql$v-server" "postgresql$v-contrib" || { echo "Error: could not install PostgreSQL $v"; return 1; }
    if [[ ! -f "$d/PG_VERSION" ]]; then
        PGSETUP_INITDB_OPTIONS="$opt" "/usr/pgsql-$v/bin/postgresql-$v-setup" initdb || return 1
        cat > "$d/pg_hba.conf" <<'EOF'
# root and postgres log in as postgres without a password on this server,
# everyone else needs a password. The map cmmroot is in pg_ident.conf
# TYPE  DATABASE     USER      ADDRESS         METHOD
local   all          postgres                  peer map=cmmroot
local   replication  postgres                  peer map=cmmroot
local   all          all                       scram-sha-256
host    all          all       127.0.0.1/32    scram-sha-256
host    all          all       ::1/128         scram-sha-256
EOF
        printf 'cmmroot root postgres\ncmmroot postgres postgres\n' >> "$d/pg_ident.conf"
    fi
    systemctl enable --now "postgresql-$v" && [[ "$(pgsql_sql "$v" 'select 1')" = '1' ]] || {
        echo "Error: PostgreSQL $v did not start. See: journalctl -u postgresql-$v"
        return 1
    }
    echo "PostgreSQL $(pgsql_sql "$v" 'show server_version') is running, data is in $d"
}

postgresqlinstall() {
    # to allow to persist on centmin mod code updates
    # create persistent config file at /etc/centminmod/custom_config.inc
    # and add to it the line:
    # POSTGRESQL=y
    #
    # to update postgresql server via yum use
    # yum -y update postgresql18 postgresql18-devel postgresql18-contrib postgresql18-libs postgresql18-server --disableplugin=priorities
    local have
    have=$(pgsql_clusters | xargs)
    pgsql_repo_setup && pgsql_client_install || return 1
    if [[ "$POSTGRESQL_SERVER" != [yY] ]]; then
        echo "POSTGRESQL_SERVER is not 'y': PostgreSQL client files only, no server is installed"
    elif [[ "$have" ]]; then
        echo "PostgreSQL $have already has data here, no second server is created. To change the version use centmin.sh menu 8 option 4"
        if [[ "$(pgsql_running)" ]]; then
            :
        elif [[ "$have" = *' '* ]]; then
            echo "None of them is running. Start the version your sites used last, a failed upgrade leaves a newer folder without your data"
        else
            echo "It is not running. To start it: dnf install postgresql${have//./}-server && systemctl enable --now postgresql-$have"
        fi
    elif [[ -f /var/lib/pgsql/data/PG_VERSION ]] || grep -qrs PGDATA /etc/systemd/system/postgresql* || systemctl is-active --quiet 'postgresql*'; then
        echo "Another PostgreSQL server that centmin.sh does not manage is already here, no second server is created"
    elif [[ -n "$CMM_PHP_SLOT" || "$CMM_AUTOUPDATE_RUN" = [yY] ]]; then
        echo "This build does not create a PostgreSQL server. To create one use centmin.sh menu 8 option 1"
    else
        pgsql_server_install "$POSTGRESQL_BRANCHVER"
    fi
}
