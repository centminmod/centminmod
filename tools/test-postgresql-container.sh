#!/bin/bash
# shellcheck disable=SC1091,SC2034,SC2068
# Runs centmin.sh menu 8 (inc/postgresql.inc, inc/postgresql_submenu.inc, inc/psqladmin.inc)
# with the real PGDG packages in a throwaway AlmaLinux container.
#
#   tools/test-postgresql-container.sh 8|9|10 [install|admin|upgrade|failure|remove ...]
#
# CMM_PG_IMAGE replaces the almalinux image. Containers have no systemd, so a stand-in
# systemctl starts the servers with pg_ctl. With CMM_PG_SYSTEMD=y the real one is used
SECTIONS='install admin upgrade failure remove'

if [[ "${1:-}" != --inside ]]; then
  el=${1:?Usage: $0 8|9|10 [section ...]}
  shift
  repo=$(readlink -f "$(dirname "$0")/..")
  # Centmin Mod is x86_64 only, an ARM Mac would pull the ARM image
  exec docker run --rm --platform linux/amd64 --memory 2g --cpus 2 --tmpfs /work:size=1g,mode=1777 -v "$repo:/repo:ro" \
    "${CMM_PG_IMAGE:-almalinux:$el}" bash /repo/tools/test-postgresql-container.sh --inside "$el" "$@"
fi

shift
EL=$1
shift
FAILED=0
CENTOS_EIGHT='' CENTOS_NINE='' CENTOS_TEN=''
case "$EL" in 8) CENTOS_EIGHT=8 ;; 9) CENTOS_NINE=9 ;; 10) CENTOS_TEN=10 ;; esac
YUMDNFBIN=dnf DIR_TMP=/svr-setup FORCE_IPVFOUR=n POSTGRESQL_SERVER=y POSTGRESQL_BRANCHVER=18 PDOPGSQL_PHPVER='' CMM_PHP_SLOT='' CMM_AUTOUPDATE_RUN=''
CENTMINLOGDIR=/root/centminlogs SCRIPT_VERSION=test DT=test boldred='' boldgreen='' boldyellow=''
export LC_ALL=C.UTF-8
NEWEST=19
[[ "$EL" != 8 ]] || NEWEST=18
cecho() { echo "$1"; }
centminlog() { :; }
clear() { :; }
php_libs_lock_warn() { echo "php_libs_lock_warn called"; }
mkdir -p "$DIR_TMP" "$CENTMINLOGDIR" /run/standin

fake_systemctl() {
  cat > /usr/local/bin/systemctl <<'EOF'
#!/bin/bash
# stand-in: starts postgresql-NN with pg_ctl. /run/standin/fail-NN makes its start fail.
# Like systemd it only knows servers it started itself, their process id is in main-NN
cmd=$1 now='' quiet='' rc=0 units=()
shift
for a in "$@"; do
  case $a in --now) now=y ;; --quiet) quiet=y ;; -p|Environment|--no-pager) ;; *) units+=("${a%.service}") ;; esac
done
[[ "${units[0]}" != 'postgresql*' && "${units[0]}" != 'postgresql-*' ]] || { units=(); for v in 16 17 18 19; do units+=("postgresql-$v"); done; any=y; }
for u in "${units[@]}"; do
  v=${u#postgresql-} d=/var/lib/pgsql/${u#postgresql-}/data m=/run/standin/main-${u#postgresql-}
  ctl() { [[ -x /usr/pgsql-$v/bin/pg_ctl ]] && (cd / && runuser -u postgres -- /usr/pgsql-$v/bin/pg_ctl -s -D $d "$@" >/dev/null 2>&1); }
  active() { [[ -s $m ]] && kill -0 "$(<$m)" 2>/dev/null; }
  start() { active || { [[ ! -e /run/standin/fail-$v ]] && ctl -w -t 30 -l /var/lib/pgsql/$v/start.log start && head -1 $d/postmaster.pid > $m; } || { echo "stand-in: $u did not start" >&2; rc=1; }; }
  stop() { ! active || ctl -w -m fast stop; }
  case $cmd in
    show) echo "Environment=PGDATA=$d/" ;;
    is-active) if active; then [[ $quiet ]] || echo active; up=y; else [[ $quiet ]] || echo inactive; rc=3; fi ;;
    is-enabled) [[ -e /run/standin/boot-$v ]] && echo enabled || { echo disabled; rc=1; } ;;
    enable) touch /run/standin/boot-$v; [[ ! $now ]] || start ;;
    disable) rm -f /run/standin/boot-$v; [[ ! $now ]] || stop ;;
    start) start ;;
    restart) stop; start ;;
    stop) stop ;;
    reload) ctl reload ;;
  esac
done
[[ ! ${any:-} || ! ${up:-} ]] || rc=0
exit $rc
EOF
  chmod +x /usr/local/bin/systemctl
  hash -r
}

check() { # check TEXT EXPECTED ACTUAL
  if [[ "$2" = "$3" ]]; then echo "ok    $1"; else echo "FAIL  $1: expected [$2], got [$3]"; FAILED=1; fi
}
has() { # has TEXT PATTERN OUTPUT
  if grep -qE -- "$2" <<< "$3"; then echo "ok    $1"; else echo "FAIL  $1: no [$2] in: $3"; FAILED=1; fi
}
reset() {
  local v
  for v in 19 18 17 16; do systemctl disable --now "postgresql-$v" 2>/dev/null; done
  rm -rf /var/lib/pgsql/*/data /var/lib/pgsql/*/data.unused-* /run/standin/* /var/lib/pgsql/*.s[hq]* /var/lib/pgsql/clone
}
can_clone() { cp --reflink=always /var/lib/pgsql/17/data/PG_VERSION /var/lib/pgsql/clone 2>/dev/null && rm /var/lib/pgsql/clone; }
boot() { local v; for v in 19 18 17 16; do [[ "$(systemctl is-enabled "postgresql-$v" 2>/dev/null)" != enabled ]] || echo "$v"; done | xargs; }
# the libpq that every program without a fixed path gets, as major version
libpq() { python3 -c "import ctypes; print(ctypes.CDLL('libpq.so.5').PQlibVersion() // 10000)"; }
# interrupt SIGNAL OLD NEW [ACTION]: upgrade in an own process group and signal all of it while
# pg_upgrade has the old server running for its dump, as Ctrl-C or a lost SSH connection does
interrupt() {
  local b="/usr/pgsql-$3/bin" p
  rm -f /work/dumping
  dnf -y -q install "postgresql$3-server" > /dev/null 2>&1
  mv "$b/pg_dump" "$b/pg_dump.real"
  printf '#!/bin/bash\n[[ " $* " != *" --binary-upgrade "* ]] || { touch /work/dumping; sleep 3; }\nexec %s/pg_dump.real "$@"\n' "$b" > "$b/pg_dump"
  chmod 755 "$b/pg_dump"
  set -m
  (pgsql_upgrade "$2" "$3" "${4:-}" > /work/out 2>&1; echo $? > /work/rc) &
  p=$!
  set +m
  timeout 60 bash -c 'until [[ -e /work/dumping ]]; do sleep 0.2; done'
  kill "-$1" -- "-$p"
  wait "$p"
  mv -f "$b/pg_dump.real" "$b/pg_dump"
  rc=$(cat /work/rc)
}
as_nobody() { runuser -u nobody -- psql -w -XAtc 'select 1' -h /run/postgresql -U postgres -d postgres 2>&1; }

section_install() {
  local out v
  for v in 14 15 $([[ "$EL" != 8 ]] || echo 19); do
    POSTGRESQL_BRANCHVER=$v postgresqlinstall > /work/out 2>&1
    check "install $v is refused" 1 $?
  done
  CMM_PHP_SLOT=83 postgresqlinstall > /work/out 2>&1
  check "slot build returns 0" 0 $?
  CMM_AUTOUPDATE_RUN=y postgresqlinstall > /work/out 2>&1
  POSTGRESQL_SERVER=n postgresqlinstall > /work/out 2>&1
  check "slot, unattended and client only builds create no server" '' "$(pgsql_clusters)"
  # a server whose data folder a systemd override moved away
  mkdir -p /etc/systemd/system/postgresql-17.service.d
  printf '[Service]\nEnvironment=PGDATA=/srv/pg17\n' > /etc/systemd/system/postgresql-17.service.d/t.conf
  out=$(postgresqlinstall 2>&1)
  rm -rf /etc/systemd/system/postgresql-17.service.d
  has "a server with its data elsewhere is seen" 'Another PostgreSQL server' "$out"
  check "and gets no second server" '' "$(pgsql_clusters)"
  check "PHP has its pg_config" 0 "$(/usr/bin/pg_config --version >/dev/null; echo $?)"

  POSTGRESQL_BRANCHVER=17 postgresqlinstall > /work/out 2>&1
  check "install 17 returns 0" 0 $?
  check "PHP gets the libpq it was built with, not that of server 17" 18 "$(libpq)"
  check "17 runs and starts at boot" '17 17' "$(pgsql_running) $(boot)"
  check "encoding, provider, checksums" 'UTF8 b on' "$(pgsql_sql 17 "select pg_encoding_to_char(encoding) || ' ' || datlocprovider::text || ' ' || current_setting('data_checksums') from pg_database where datname = 'template1'")"
  check "no trust rule, no rule error" '0 0' "$(pgsql_sql 17 "select count(*) filter (where auth_method = 'trust') || ' ' || count(*) filter (where error is not null) from pg_hba_file_rules")"
  has "nobody can not log in as postgres" 'Peer authentication failed' "$(as_nobody)"
  check "root logs in without a password" 1 "$(psql -w -XAtc 'select 1' -U postgres)"
  pgsql_sql 17 "create role app login password 'x1'" && check "password login through the socket" 1 "$(PGPASSWORD=x1 psql -w -XAtc 'select 1' -U app -h /run/postgresql postgres)"

  out=$(postgresqlinstall 2>&1)
  check "default 18 on a host with 17 returns 0" 0 $?
  has "it says why" 'PostgreSQL 17 already has data here' "$out"
  check "no second server" '17 17 17' "$(pgsql_clusters) $(pgsql_running) $(boot)"
  systemctl stop postgresql-17
  out=$(postgresqlinstall 2>&1)
  has "a stopped server is reported" 'systemctl enable --now postgresql-17' "$out"
  check "no second server next to a stopped one" '17 ' "$(pgsql_clusters) $(pgsql_running)"

  mkdir -p /var/lib/pgsql/18/data
  echo 18 > /var/lib/pgsql/18/data/PG_VERSION
  has "two stopped versions: no command that starts the wrong one" '^None of them is running' "$(postgresqlinstall 2>&1)"
  rm -rf /var/lib/pgsql/18/data

  # an edited repo file keeps rpm from adding new major versions
  local repo=/etc/yum.repos.d/pgdg-redhat-all.repo
  cp "$repo" "$repo.rpmnew"
  sed -i '/^\[pgdg18\]/,/^\[/d; /^priority/d' "$repo"
  pgsql_repo_setup > /work/out 2>&1
  check "a parked repo file is used, with a backup" 'y y n' "$(grep -q '^\[pgdg18\]' "$repo" && echo y) $(ls "$repo".bak-* >/dev/null && echo y) $([[ -e "$repo.rpmnew" ]] || echo n)"
  [[ "$EL" != 10 ]] || {
    sed -i '0,/^priority/{/^priority/d}' "$repo"
    pgsql_repo_setup > /work/out 2>&1
    check "every EL10 repo has one priority" "$(grep -c '^\[' "$repo")" "$(grep -c '^priority=1$' "$repo")"
  }
}

section_admin() {
  local out
  pgsql_server_install 18 > /work/out 2>&1
  PGSQL_AUTH=peer
  out=$(create_pgsql_role_and_db 2>&1 <<< $'alice\nalicedb\npw-alice\npw-alice')
  has "create role and database" "^Ok: Role 'alice' and database 'alicedb'" "$out"
  check "alice logs in" 1 "$(PGPASSWORD=pw-alice psql -w -XAtc 'select 1' -h localhost -U alice alicedb)"
  out=$(create_pgsql_role_and_db 2>&1 <<< $'mallory\nalicedb')
  has "a taken database name is an error" "^Error: Role 'mallory' now exists" "$out"
  check "mallory gets nothing in alicedb" 'f f' "$(pgsql_sql 18 "select has_database_privilege('mallory', 'alicedb', 'create')::text::char || ' ' || has_database_privilege('mallory', 'alicedb', 'connect')::text::char")"
  out=$(create_pgsql_role_and_db 2>&1 <<< $'alice\nnew\npw\npw')
  has "a taken role name is an error" 'nothing was changed' "$out"
  out=$(create_pgsql_role_and_db 2>&1 <<< $'o\'brien\nmy-app\npw\npw')
  has "names with quotes and dashes" '^Ok: ' "$out"
  has "grants of o'brien" 'my-app +\| t +\| t' "$(list_role_grants 2>&1 <<< "o'brien")"
  has "add a database to a role" '^Ok: ' "$(add_db_to_existing_role 2>&1 <<< $'mallory\nmdb')"
  has "delete an unknown role" '^Error: ' "$(delete_role 2>&1 <<< $'nosuch\nnosuch')"
  has "delete an unknown database" '^Error: ' "$(delete_database 2>&1 <<< $'nosuch\nnosuch')"
  has "a role that owns a database stays" 'owner of database mdb' "$(delete_role 2>&1 <<< $'mallory\nmallory')"
  out='x"; ALTER ROLE mallory SUPERUSER; --'
  has "SQL in a name stays a name" '^Error: ' "$(delete_role 2>&1 <<< "$out"$'\n'"$out")"
  check "mallory is no superuser" f "$(pgsql_sql 18 "select rolsuper from pg_roles where rolname = 'mallory'")"
  has "different passwords" '^Error: ' "$(change_role_password 2>&1 <<< $'alice\na\nb')"
  has "an empty password is an error" '^Error: Changing password' "$(change_role_password 2>&1 <<< $'mallory\n\n')"
  has "delete database" '^Ok: ' "$(delete_database 2>&1 <<< $'mdb\nmdb')"
  has "delete role" '^Ok: ' "$(delete_role 2>&1 <<< $'mallory\nmallory')"
  for out in postgresql_submenu postgresql_upgrade_menu pgsql_admin_menu; do
    check "$out stops at the end of input" 1 "$("$out" < /dev/null 2>&1 | head -c 20000 | grep -c 'Back to')"
  done
}

# a server with everything an upgrade must keep
old_server() {
  local d="/var/lib/pgsql/$1/data"
  pgsql_server_install "$1" > /work/out 2>&1
  openssl req -new -x509 -days 2 -nodes -subj /CN=t -out "$d/server.crt" -keyout "$d/server.key" 2>/dev/null
  mkdir "$d/certs" "$d/crl"
  touch "$d/crl/mine"
  cp "$d/server.key" "$d/certs/my.key"
  chown -R postgres: "$d"/server.* "$d/certs" "$d/crl"
  chmod 600 "$d/server.key" "$d/certs/my.key"
  sed -i "s/^max_connections = .*/max_connections = 222/; s/^#jit = .*/jit = off/" "$d/postgresql.conf"
  cat >> "$d/postgresql.conf" <<EOF
port = 5433
ssl = on
ssl_key_file = '$d/certs/my.key'
ssl_crl_dir = 'crl'
log_line_prefix = 'it''s a \\\\ %m \\n'
shared_preload_libraries = 'pg_stat_statements'
pg_stat_statements.max = 1234
myapp.tenant = 'x'
archive_mode = on
archive_command = 'test ! -f /work/wal/%f && cp %p /work/wal/%f'
EOF
  echo 'host all all 10.9.8.0/24 scram-sha-256' >> "$d/pg_hba.conf"
  install -d -o postgres /work/wal
  systemctl restart "postgresql-$1"
  pgsql_sql "$1" "alter system set work_mem = '33MB'" && pgsql_sql "$1" 'select pg_reload_conf()' >/dev/null
  pgsql_sql "$1" "create extension pg_stat_statements; create table t as select g a, md5(g::text) b from generate_series(1, 50000) g"
  pgsql_sql "$1" "create database icu template template0 locale_provider icu icu_locale 'de-DE'" && pgsql_sql "$1" 'create extension hstore; create table t (a int)' icu
  pgsql_sql "$1" 'select pg_switch_wal()' >/dev/null
}
state() {
  pgsql_sql "$1" "select count(*) || ' ' || sum(hashtext(b)::bigint) from t"
  pgsql_sql "$1" "select string_agg(current_setting(k), '|') from unnest(array['port', 'max_connections', 'work_mem', 'jit', 'ssl', 'log_line_prefix', 'pg_stat_statements.max', 'myapp.tenant', 'archive_mode', 'data_checksums']) k"
  pgsql_sql "$1" "select count(*) from pg_hba_file_rules where address = '10.9.8.0' or auth_method = 'trust' or error is not null"
  pgsql_sql "$1" "select datlocprovider::text || ' ' || pg_encoding_to_char(encoding) from pg_database where datname = 'icu'"
  pgsql_sql "$1" "select string_agg(extname, ' ' order by extname) from pg_extension" icu
}

section_upgrade() {
  local before out wal rc
  pgsql_repo_setup > /dev/null 2>&1
  old_server 16
  before=$(state 16)
  echo '# saved rules' > /var/lib/pgsql/16/data/pg_hba.conf.migrated
  check "test server is as meant" "$(printf '%s\n' "$(pgsql_sql 16 "select count(*) || ' ' || sum(hashtext(b)::bigint) from t")" "5433|222|33MB|off|on|it's a \\ %m "$'\n'"|1234|x|on|on" 1 'i UTF8' 'hstore plpgsql')" "$before"
  has "targets, newest first" "^$NEWEST .*17\$" "$(pgsql_upgrade_targets 16 | xargs)"
  sleep 1
  wal=$(ls /work/wal)
  out=$(pgsql_upgrade 16 17 check 2>&1)
  rc=$?
  has "test only passes" '^Test passed' "$out"
  check "test only: 16 runs, 17 has no server" "0 16 16 16" "$rc $(pgsql_running) $(pgsql_clusters) $(boot)"
  check "the new server never wrote to the WAL archive" "$wal" "$(ls /work/wal)"

  interrupt HUP 16 17
  [[ "$rc" = 0 ]] || cat /work/out
  check "16 to 17, SSH connection lost during the dump" "0 17 17" "$rc $(pgsql_running) $(boot)"
  check "the folder of ssl_crl_dir was copied" mine "$(ls /var/lib/pgsql/17/data/crl)"
  check "data, settings, rules and locale are the same" "$before" "$(state 17)"
  check "access rules saved by an older menu 8 come along" '# saved rules' "$(cat /var/lib/pgsql/17/data/pg_hba.conf.migrated)"
  check "the old key path was moved" /var/lib/pgsql/17/data/certs/my.key "$(pgsql_sql 17 'show ssl_key_file')"
  has "nobody can not log in as postgres" 'Peer authentication failed' "$(runuser -u nobody -- psql -w -XAtc 'select 1' -h /run/postgresql -p 5433 -U postgres 2>&1)"
  check "statistics exist" t "$(pgsql_sql 17 "select count(*) > 0 from pg_stats where tablename = 't'")"
  has "status shows the running version" 'PostgreSQL 17\.' "$(pgsql_status 2>&1)"

  interrupt INT 17 "$NEWEST"
  [[ "$rc" = 0 ]] || cat /work/out
  check "17 to $NEWEST, Ctrl-C during the dump" "0 $NEWEST $NEWEST" "$rc $(pgsql_running) $(boot)"
  check "data, settings, rules and locale are the same again" "$before" "$(state "$NEWEST")"
  check "the old data is still there" "$NEWEST 17 16" "$(pgsql_clusters | xargs)"
  check "going back works" "$before" "$(systemctl stop "postgresql-$NEWEST"; systemctl start postgresql-17; state 17)"
  check "no script of pg_upgrade is left" '' "$(ls /var/lib/pgsql/*.s[hq]* 2>/dev/null)"
}

section_failure() {
  local before out rc
  pgsql_repo_setup > /dev/null 2>&1
  # no checksums, like every server that menu 8 made before PostgreSQL 18
  PGSETUP_INITDB_OPTIONS='' /usr/pgsql-17/bin/postgresql-17-setup initdb > /dev/null
  systemctl enable --now postgresql-17
  pgsql_sql 17 "create table t as select g a, md5(g::text) b from generate_series(1, 50000) g"
  before=$(state 17 2>/dev/null)
  same() { check "$1: 17 runs with all its data" "1 17 17 $before" "$rc $(pgsql_running) $(boot) $(state 17 2>/dev/null)"; }

  pgsql_sql 17 'alter system set max_connections = 300' && pgsql_sql 17 'select pg_reload_conf()' > /dev/null
  sleep 1
  out=$(pgsql_upgrade 17 18 2>&1); rc=$?
  has "a setting that waits for a restart stops it" 'STOP: .*max_connections' "$out"
  has "status names that setting" 'waits for a restart: max_connections' "$(pgsql_status 2>&1)"
  pgsql_sql 17 'alter system reset max_connections' && pgsql_sql 17 'select pg_reload_conf()' > /dev/null
  sleep 1
  same "waiting setting"

  cp /usr/pgsql-17/lib/pg_stat_statements.so /usr/pgsql-17/lib/onlyold.so
  pgsql_sql 17 "alter system set shared_preload_libraries = 'onlyold'"
  systemctl restart postgresql-17
  out=$(pgsql_upgrade 17 18 2>&1); rc=$?
  has "a library that 18 does not have stops it" 'STOP: PostgreSQL 18 does not start' "$out"
  has "the reason is shown" 'onlyold' "$out"
  pgsql_sql 17 'alter system reset shared_preload_libraries'
  systemctl restart postgresql-17
  same "missing library"

  pgsql_sql 17 'create view broken as select wal_write from pg_stat_wal'
  out=$(pgsql_upgrade 17 18 2>&1); rc=$?
  has "a failed restore says so" 'upgrade to PostgreSQL 18 failed' "$out"
  same "failed restore"
  pgsql_sql 17 'drop view broken'

  if [[ "${CMM_PG_SYSTEMD:-}" = y ]]; then
    mkdir -p /etc/systemd/system/postgresql-18.service.d
    printf '[Service]\nExecStartPre=/bin/false\n' > /etc/systemd/system/postgresql-18.service.d/t.conf
    systemctl daemon-reload
  fi
  touch /run/standin/fail-18
  out=$(pgsql_upgrade 17 18 2>&1); rc=$?
  same "18 can not start"
  rm -rf /run/standin/fail-18 /etc/systemd/system/postgresql-18.service.d
  [[ "${CMM_PG_SYSTEMD:-}" != y ]] || systemctl daemon-reload

  # pg_upgrade is killed while the old server runs outside systemd for its dump
  interrupt TERM 17 18
  sleep 5
  has "the upgrade was killed" 'upgrade to PostgreSQL 18 failed' "$(cat /work/out)"
  same "killed upgrade"
  check "no other server is left behind" 1 "$(pgrep -cf '^/usr/pgsql-[0-9]*/bin/postgres ')"

  # not enough space: LINK must be typed
  df() { echo x; echo 'x x x 1 x x'; }
  if can_clone; then
    out=$(pgsql_upgrade 17 18 checksums 2>&1 <<< LINK); rc=$?
    same "no disk space for checksums"
  else
    out=$(pgsql_upgrade 17 18 2>&1 <<< 'no'); rc=$?
    same "no disk space"
    touch /run/standin/fail-18
    mv /usr/pgsql-18/bin/pg_upgrade /usr/pgsql-18/bin/pg_upgrade.real
    # fails after the link step, before the new server ever starts
    printf '#!/bin/bash\n/usr/pgsql-18/bin/pg_upgrade.real "$@" || exit\n[[ " $* " = *" --check "* ]]\n' > /usr/pgsql-18/bin/pg_upgrade
    chmod 755 /usr/pgsql-18/bin/pg_upgrade
    out=$(pgsql_upgrade 17 18 2>&1 <<< LINK); rc=$?
    mv -f /usr/pgsql-18/bin/pg_upgrade.real /usr/pgsql-18/bin/pg_upgrade
    same "link upgrade that fails before the first start"
    rm -f /run/standin/fail-18
  fi
  unset -f df

  out=$(pgsql_upgrade 17 18 checksums 2>&1); rc=$?
  [[ "$rc" = 0 ]] || echo "$out"
  check "the retry works, with checksums on" "0 18 18 on" "$rc $(pgsql_running) $(boot) $(pgsql_sql 18 'show data_checksums')"
  check "same rows" "$(head -1 <<< "$before")" "$(state 18 2>/dev/null | head -1)"
  systemctl stop postgresql-18
  has "checksums are right" 'Bad checksums: +0' "$(runuser -u postgres -- /usr/pgsql-18/bin/pg_checksums --check -D /var/lib/pgsql/18/data)"
}

section_remove() {
  local out f=/var/lib/pgsql/18/data/pg_hba.conf
  pgsql_repo_setup > /dev/null 2>&1
  pgsql_client_install > /dev/null 2>&1
  pgsql_server_install 17 > /dev/null 2>&1
  has "a running server is never offered" 'There is no old' "$(pgsql_remove_old 2>&1 <<< $'1\n17')"
  pgsql_sql 17 'create table t as select generate_series(1, 1000) a'
  pgsql_upgrade 17 18 check > /work/out 2>&1
  can_clone && out='clone' || { out='link'; df() { echo x; echo 'x x x 1 x x'; }; }
  pgsql_upgrade 17 18 checksums >> /work/out 2>&1 <<< LINK || cat /work/out
  unset -f df
  check "upgrade in $out mode (link: disk full, LINK typed)" "$out on 1000" "$([[ -e /var/lib/pgsql/17/data/global/pg_control.old ]] && echo link || echo clone) $(pgsql_sql 18 'show data_checksums') $(pgsql_sql 18 'select count(*) from t')"
  out=$(pgsql_remove_old 2>&1 <<< $'1\n18')
  check "the wrong version number deletes nothing" "18 17" "$(pgsql_clusters | xargs)"
  has "the list has the old and the unused folder" '2\)\. /var/lib/pgsql/18/data.unused-' "$out"
  has "the unused folder is deleted" 'Deleted /var/lib/pgsql/18/data.unused-' "$(pgsql_remove_old 2>&1 <<< $'2\n18')"

  # menu 8 before this version: 17 went back to work, both start at boot, 18 has trust rules
  systemctl enable postgresql-17 2>/dev/null
  cp "$f" "$f.migrated"
  sed -i 's/scram-sha-256/trust/' "$f"
  out=$(pgsql_status 2>&1)
  has "status: two services at boot" 'more than one PostgreSQL service starts at boot: 18 17' "$out"
  has "status: trust rule" "WARNING: $f has a trust rule" "$out"
  has "status: how to get the old rules back" "$f.migrated $f && systemctl reload postgresql-18" "$out"
  install -o postgres -g postgres -m 600 "$f.migrated" "$f" && systemctl reload postgresql-18
  check "that command works" '' "$(pgsql_status 2>&1 | grep trust)"
  systemctl disable postgresql-17 2>/dev/null

  out=$(pgsql_remove_old 2>&1 <<< $'1\n17\ny')
  has "17 is deleted" 'Deleted /var/lib/pgsql/17/data' "$out"
  check "18 still runs, the 17 packages are gone" "18 18 0" "$(pgsql_clusters) $(pgsql_running) $(rpm -qa 'postgresql17*' | wc -l)"
  systemctl restart postgresql-18
  check "18 has its rows without the 17 folder" 1000 "$(pgsql_sql 18 'select count(*) from t')"
  check "PHP still finds its libpq" 18 "$(libpq)"
}

# one-time setup. The container images have no sudo and no openssl command
rpm -q sudo openssl wget procps-ng util-linux python3 which >/dev/null || dnf -y -q install sudo openssl wget procps-ng util-linux which python3 >/dev/null
[[ "${CMM_PG_SYSTEMD:-}" = y ]] || fake_systemctl
source /repo/inc/postgresql.inc
source /repo/inc/postgresql_submenu.inc
source /repo/inc/psqladmin.inc
chmod 1777 /work
for s in ${@:-$SECTIONS}; do
  echo "== EL$EL $s"
  start=$SECONDS
  reset
  "section_$s"
  echo "== EL$EL $s took $((SECONDS - start))s"
done
[[ "$FAILED" = 0 ]] && echo "All PostgreSQL container tests passed on EL$EL"
exit "$FAILED"
