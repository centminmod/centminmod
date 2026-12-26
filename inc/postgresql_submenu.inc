#!/bin/bash
# shellcheck source=/dev/null
# shellcheck disable=SC2154
#######################################################################################
# PostgreSQL Server Sub Menu
# File: /inc/postgresql_submenu.inc
# Simple submenu pattern (based on redis_submenu.inc)
#######################################################################################

postgresql_submenu() {
  while :; do
    echo
    cecho "--------------------------------------------------------" "$boldyellow"
    cecho "         PostgreSQL Server Sub-Menu                     " "$boldgreen"
    cecho "--------------------------------------------------------" "$boldyellow"
    cecho "1). Install PostgreSQL Server" "$boldgreen"
    cecho "2). PostgreSQL User/Database Management" "$boldgreen"
    cecho "3). PostgreSQL Status and Checks" "$boldgreen"
    cecho "4). Upgrade PostgreSQL to a newer major version" "$boldgreen"
    cecho "5). Back to Main menu" "$boldgreen"
    cecho "--------------------------------------------------------" "$boldyellow"

    read -rep "Enter option [ 1 - 5 ] " pgsqloption || break
    cecho "--------------------------------------------------------" "$boldyellow"

    case "$pgsqloption" in
      1)
        centminlog
        {
          postgresqlinstall || cecho "PostgreSQL was not installed, see the error above" "$boldred"
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_install.log"
        ;;
      2)
        pgsql_admin_menu
        ;;
      3)
        pgsql_status
        ;;
      4)
        postgresql_upgrade_menu
        ;;
      5)
        break
        ;;
      *)
        echo "Invalid option, please try again."
        ;;
    esac
  done
}

postgresql_upgrade_menu() {
  local old new targets action answer log
  while :; do
    old=$(pgsql_running | xargs)
    echo
    cecho "--------------------------------------------------------" "$boldyellow"
    cecho "         PostgreSQL Upgrade (running: ${old:-none})" "$boldgreen"
    cecho "--------------------------------------------------------" "$boldyellow"
    cecho "1). Test the upgrade only, no downtime" "$boldgreen"
    cecho "2). Upgrade" "$boldgreen"
    cecho "3). Remove the old version after an upgrade" "$boldgreen"
    cecho "4). Back to PostgreSQL Menu" "$boldgreen"
    cecho "--------------------------------------------------------" "$boldyellow"

    read -rep "Enter option [ 1 - 4 ] " pgupgradeoption || break
    cecho "--------------------------------------------------------" "$boldyellow"

    case "$pgupgradeoption" in
      1|2)
        if [[ "$old" != "${old% *}" || -z "$old" ]]; then
          cecho "Exactly one PostgreSQL service must run for an upgrade" "$boldred"
          continue
        fi
        pgsql_repo_setup || continue
        targets=$(pgsql_upgrade_targets "$old" | xargs)
        if [[ -z "$targets" ]]; then
          echo "There is no newer PostgreSQL version than $old for this server"
          continue
        fi
        read -rep "Upgrade PostgreSQL $old to which version? [ $targets ]: " new
        [[ -n "$new" && " $targets " = *" $new "* ]] || { echo "Invalid version, please try again."; continue; }
        action=check
        if [[ "$pgupgradeoption" = 2 ]]; then
          action=''
          echo
          echo "PostgreSQL is down during the upgrade, from seconds to minutes. Ctrl-C or a lost SSH"
          echo "connection do not stop it then. The data of PostgreSQL $old stays until you remove it."
          echo "A backup of all databases: (umask 077; cd / && runuser -u postgres -- pg_dumpall > /root/postgresql-all.sql)"
          read -rep "Do you have a backup and want to upgrade PostgreSQL $old to $new now? [y/n]: " answer
          [[ "$answer" = [yY] ]] || { echo "Upgrade cancelled."; continue; }
          if [[ "$(pgsql_sql "$old" 'show data_checksums')" = 'off' ]]; then
            read -rep "Data checksums find damaged data and are off. Turn them on during the upgrade? [Y/n]: " answer
            [[ "$answer" = [nN] ]] || action=checksums
          fi
        fi
        centminlog
        log="${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_upgrade_${old}_to_${new}.log"
        echo "Log: $log"
        {
          pgsql_upgrade "$old" "$new" "$action"
        } 2>&1 | (trap '' INT HUP TERM; tee -p "$log")
        echo "Log: $log"
        ;;
      3)
        centminlog
        {
          pgsql_remove_old
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_remove_old.log"
        ;;
      4) break ;;
      *) echo "Invalid option, please try again." ;;
    esac
  done
}

#######################################################################################
# PostgreSQL Status and Checks
#######################################################################################
pgsql_status() {
  local v d f boot='' found='' running
  running=$(pgsql_running | xargs)
  echo
  for v in $PGSQL_KNOWN; do
    d="/var/lib/pgsql/$v/data"
    [[ -x "/usr/pgsql-$v/bin/postgres" || -f "$d/PG_VERSION" ]] || continue
    found=y
    f=$(systemctl is-enabled "postgresql-$v" 2>/dev/null)
    [[ "$f" != 'enabled' ]] || boot+=" $v"
    printf 'PostgreSQL %-3s service: %-9s at boot: %-9s data: %s\n' "$v" "$(systemctl is-active "postgresql-$v")" "${f:-none}" "$([[ -f "$d/PG_VERSION" ]] && du -sh "$d/" 2>/dev/null | cut -f1 || echo none)"
  done
  [[ -n "$found" ]] || { cecho "PostgreSQL is not installed" "$boldred"; return; }

  for v in $running; do
    pgsql_sql "$v" "select format(E'\nPostgreSQL %s\nport: %s, listens on: %s\ndata folder: %s\ndata checksums: %s', current_setting('server_version'), current_setting('port'), current_setting('listen_addresses'), current_setting('data_directory'), current_setting('data_checksums'))" ||
      cecho "PostgreSQL $v runs, but postgres can not log in through the socket with the data folder /var/lib/pgsql/$v/data" "$boldred"
    pgsql_sql "$v" "select 'Setting is wrong or waits for a restart: ' || coalesce(name, sourcefile || ' line ' || sourceline) || ', ' || error from pg_file_settings where error is not null"
  done
  echo
  [[ "$running" = "${running% *}" ]] || cecho "WARNING: more than one PostgreSQL service runs: $running" "$boldred"
  [[ -n "$running" ]] || cecho "WARNING: no PostgreSQL service runs" "$boldred"
  boot=${boot# }
  [[ "$boot" = "${boot% *}" ]] || cecho "WARNING: more than one PostgreSQL service starts at boot: $boot. Run systemctl disable postgresql-NN for the version you do not use" "$boldred"
  for f in /var/lib/pgsql/*/data/pg_hba.conf; do
    grep -qsE '^[[:space:]]*(local|host)[^#]*[[:space:]]trust([[:space:]]|$)' "$f" || continue
    cecho "WARNING: $f has a trust rule. Local users can log in as any PostgreSQL user without a password" "$boldred"
    if [[ -f "$f.migrated" ]]; then
      v=${f#/var/lib/pgsql/}
      echo "Your access rules from before the upgrade are in $f.migrated. To use them again:"
      echo "  install -o postgres -g postgres -m 600 $f.migrated $f && systemctl reload postgresql-${v%%/*}"
    else
      echo "Change trust to peer for the postgres user on local lines and to scram-sha-256 elsewhere, then reload the service"
    fi
  done
  for d in /var/lib/pgsql/*/data.unused-*; do
    [[ ! -d "$d" ]] || echo "Unused data folder: $d ($(du -sh "$d" | cut -f1)). Remove it with option 4, then option 3"
  done
}

#######################################################################################
# PostgreSQL Major Version Upgrade
#######################################################################################

# Major versions newer than $1 that the repo offers, newest first. pg_upgrade takes over
# the locale and encoding of the old server since version 16
pgsql_upgrade_targets() {
  local v offered
  offered=$($YUMDNFBIN -q repoquery --qf '%{name}\n' 'postgresql*-server')
  for v in $PGSQL_KNOWN; do
    [[ "$v" != "$1" && "$v" != 15 ]] || break
    ! grep -qx "postgresql$v-server" <<< "$offered" || echo "$v"
  done
}

pgsql_stop() {
  cecho "STOP: $1" "$boldred"
  return 1
}

# pgsql_carry_settings OLD NEW: print the settings of the running old server as lines for
# the new version, which must be initialised and unchanged. postgresql.conf is not copied,
# a new version does not start with a setting it does not know
pgsql_carry_settings() {
  local o=$1 n=$2 k src shown v now rows pg=(runuser -u postgres -- "/usr/pgsql-$2/bin/postgres" -D "/var/lib/pgsql/$2/data" -C)
  "${pg[@]}" max_connections >/dev/null || return 1
  rows=$(pgsql_run "$o" psql -XAt -F $'\x1f' -d postgres -c "
    select f.name, regexp_replace(f.sourcefile, '.*/', ''), translate(coalesce(s.setting, f.setting), E'\\n', ' '), translate(f.setting, E'\\n', E'\\x1e')
    from pg_file_settings f left join pg_settings s using (name)
    where f.applied and f.name not in ('data_directory', 'config_file', 'hba_file', 'ident_file', 'external_pid_file')
    order by f.seqno") || return 1
  echo "# Your settings, carried over from PostgreSQL $o. Loaded last, change them here"
  while IFS=$'\x1f' read -r k src shown v; do
    [[ -n "$k" ]] || continue
    v=${v//"/var/lib/pgsql/$o/data"/"/var/lib/pgsql/$n/data"}
    v=${v//\\/\\\\}
    v=${v//\'/\'\'}
    v=${v//$'\x1e'/\\n}
    # names with a dot belong to extensions, the server accepts them unseen
    if [[ "$k" != *.* ]] && ! now=$("${pg[@]}" "$k" 2>/dev/null </dev/null); then
      echo "# not in PostgreSQL $n: $k = '$v'"
    elif [[ "$k" = *.* || "$src" != 'postgresql.conf' || "$now" != "$shown" ]]; then
      echo "$k = '$v'"
      [[ "$k" != 'max_locks_per_transaction' || "$n" -lt 19 ]] || echo "# PostgreSQL 19 counts locks in another way, double the value above"
    fi
  done <<< "$rows"
}

# pgsql_trial_start MAJOR: start it on a private socket and stop it again, next to a running
# server. "postgres -C" does not find a missing library or certificate, a real start does.
# archive_mode=off keeps its WAL out of the archive of the running server
pgsql_trial_start() {
  local v=$1 s rc ctl=(runuser -u postgres -- "/usr/pgsql-$1/bin/pg_ctl" -s -w -D "/var/lib/pgsql/$1/data")
  s=$(runuser -u postgres -- mktemp -d /var/lib/pgsql/trial.XXXXXX) || return 1
  if "${ctl[@]}" -l "$s/log" -o "-c listen_addresses='' -c unix_socket_directories=$s -c logging_collector=off -c log_destination=stderr -c huge_pages=off -c archive_mode=off" start; then
    "${ctl[@]}" -m fast stop
    rc=$?
  else
    tail -n 15 "$s/log"
    rc=1
  fi
  rm -rf "$s"
  return "$rc"
}

# pgsql_upgrade OLD NEW [check|checksums]: check stops before the downtime, checksums turns
# data checksums on. Any failure ends with the old server running and a non-zero return
pgsql_upgrade() {
  local o=$1 n=$2 action=$3 od="/var/lib/pgsql/$1/data" nd="/var/lib/pgsql/$2/data" nb="/usr/pgsql-$2/bin"
  local sums opt='' mode='' out='' db dbs ext exts pkgs='' f files need free jobs started=n rc=1
  local up=(runuser -u postgres -- "$nb/pg_upgrade" -b "/usr/pgsql-$1/bin" -B "$nb" -d "$od" -D "$nd" -O '-c archive_mode=off')
  # pg_upgrade writes its scripts and sockets here
  cd /var/lib/pgsql || return 1

  # nothing below touches the old server until its service is stopped
  [[ "$(pgsql_running | xargs)" = "$o" ]] || pgsql_stop "PostgreSQL $o must be the only running PostgreSQL service" || return 1
  sums=$(pgsql_sql "$o" 'show data_checksums') || pgsql_stop "postgres can not log in to PostgreSQL $o through the socket with the data folder $od" || return 1
  [[ "$(pgsql_sql "$o" "select (select count(*) from pg_tablespace where spcname !~ '^pg_') + (select count(*) from pg_stat_replication) + (select count(*) from pg_replication_slots) + pg_is_in_recovery()::int")" = 0 ]] ||
    pgsql_stop "This menu does not upgrade servers with own tablespaces, replicas or replication slots" || return 1
  out=$(pgsql_sql "$o" "select coalesce(name, sourcefile || ' line ' || sourceline) || ': ' || error from pg_file_settings where error is not null") && [[ -z "$out" ]] ||
    pgsql_stop "PostgreSQL $o has settings that are wrong or wait for a restart. Fix them or restart it first. $out" || return 1

  out=''
  ((n < 19)) || out=$(pgsql_sql "$o" "select rolname from pg_authid where rolpassword like 'md5%'" | xargs -d '\n')
  [[ -z "$out" ]] || echo "PostgreSQL $n warns at every login of roles with an old MD5 password. Set their password again after the upgrade: $out"

  # the new version needs the packages of every extension in use
  mapfile -t dbs < <(pgsql_sql "$o" 'select datname from pg_database where datallowconn')
  for db in "${dbs[@]}"; do
    exts+=" $(pgsql_sql "$o" 'select extname from pg_extension' "$db")" || pgsql_stop "Can not read the extensions of database $db" || return 1
  done
  exts=$(tr -s ' ' '\n' <<< "$exts" | sort -u | xargs)
  for ext in $exts; do
    f=$(rpm -qf --qf '%{NAME}\n' "/usr/pgsql-$o/share/extension/$ext.control" 2>/dev/null) && pkgs+=" $f"
  done
  ! rpm -q "postgresql${o//./}-llvmjit" >/dev/null 2>&1 || pkgs+=" postgresql${o//./}-llvmjit"
  pkgs=$(tr -s ' ' '\n' <<< "$pkgs postgresql${o//./}-server postgresql${o//./}-contrib" | sed "s/^postgresql${o//./}-/postgresql$n-/; s/_${o//./}\$/_$n/" | sort -u | xargs)
  # shellcheck disable=SC2086
  $YUMDNFBIN -y install $pkgs && $YUMDNFBIN -y upgrade $pkgs || pgsql_stop "Could not install $pkgs" || return 1
  for ext in $exts; do
    [[ -f "/usr/pgsql-$n/share/extension/$ext.control" ]] || pgsql_stop "The extension $ext is not installed for PostgreSQL $n. Install it or drop the extension first" || return 1
  done

  # new, empty cluster. Checksums must match the old one
  if [[ -n "$(ls -A "$nd" 2>/dev/null)" ]]; then
    mv "$nd" "$nd.unused-$(date +%s)" || pgsql_stop "Could not move $nd away" || return 1
  fi
  [[ "$sums" = 'off' && "$n" -ge 18 ]] && opt='--no-data-checksums'
  [[ "$sums" = 'on' && "$n" -lt 18 ]] && opt='--data-checksums'
  PGSETUP_INITDB_OPTIONS="$opt" "$nb/postgresql-$n-setup" initdb && [[ -f "$nd/PG_VERSION" ]] || pgsql_stop "Could not create $nd, see /var/lib/pgsql/$n/initdb.log" || return 1

  # settings, access rules and certificates of the old server
  runuser -u postgres -- mkdir -m 700 "$nd/conf.d" && pgsql_carry_settings "$o" "$n" > "$nd/conf.d/90-custom.conf" &&
    chown postgres:postgres "$nd/conf.d/90-custom.conf" && chmod 600 "$nd/conf.d/90-custom.conf" && echo "include_dir = 'conf.d'" >> "$nd/postgresql.conf" &&
    cp -pL "$(pgsql_sql "$o" 'show hba_file')" "$nd/pg_hba.conf" && cp -pL "$(pgsql_sql "$o" 'show ident_file')" "$nd/pg_ident.conf" ||
    pgsql_stop "Could not carry over the settings of PostgreSQL $o" || return 1
  # older versions of this menu left trust rules and saved the real ones here, pgsql_status offers them
  [[ ! -f "$od/pg_hba.conf.migrated" ]] || cp -p "$od/pg_hba.conf.migrated" "$nd/" || pgsql_stop "Could not copy $od/pg_hba.conf.migrated" || return 1
  mapfile -t files < <(pgsql_sql "$o" "select setting from pg_settings where name ~ '^ssl_.*_(file|dir)\$' and setting <> ''")
  for f in "${files[@]}"; do
    f=${f#"$od/"}
    [[ "$f" = /* || ! -e "$od/$f" ]] || (cd "$od" && cp -a --parents --remove-destination "$f" "$nd/") || pgsql_stop "Could not copy $od/$f" || return 1
  done
  pgsql_trial_start "$n" || pgsql_stop "PostgreSQL $n does not start with the settings in $nd/conf.d/90-custom.conf. PostgreSQL $o was not touched" || return 1

  # clone and copy leave the old data as it is, link does not
  for mode in --clone --copy ''; do
    [[ -n "$mode" ]] || { echo "$out"; pgsql_stop "The upgrade check failed, see above. PostgreSQL $o was not touched"; return 1; }
    out=$("${up[@]}" "$mode" --check 2>&1) && break
  done
  echo "$out"
  need=$(($(du -skL "$od" 2>/dev/null | cut -f1) * 11 / 10 / 1024))
  free=$(($(df -Pk "$nd" | awk 'NR == 2 {print $4}') / 1024))
  if [[ "$mode" = '--copy' || "$action" = 'checksums' ]] && ((need > free)); then
    echo "This upgrade needs $need MB of free disk space in $nd, there are $free MB"
    [[ "$action" != 'check' && "$mode" = '--copy' ]] || pgsql_stop "Not enough disk space. PostgreSQL $o was not touched" || return 1
    echo "It can also use the old data files without a copy. Once PostgreSQL $n has started, there is no"
    echo "way back to PostgreSQL $o without a backup, even if the upgrade fails."
    read -rep "Type LINK to accept that, anything else stops here: " f
    [[ "$f" = 'LINK' ]] || pgsql_stop "Not enough disk space. PostgreSQL $o was not touched" || return 1
    mode='--link'
    out=$("${up[@]}" "$mode" --check 2>&1) || { echo "$out"; pgsql_stop "The upgrade check failed, see above. PostgreSQL $o was not touched"; return 1; }
  fi
  if [[ "$action" = 'check' ]]; then
    mv "$nd" "$nd.unused-$(date +%s)"
    cecho "Test passed: PostgreSQL $o can be upgraded to $n (${mode#--} mode)" "$boldgreen"
    return 0
  fi

  jobs=$(nproc)
  ((jobs <= 4)) || jobs=4
  rm -f update_extensions.sql
  # downtime starts. Ctrl-C or a lost SSH connection must not stop pg_upgrade half way
  trap '' INT HUP TERM PIPE
  if systemctl stop "postgresql-$o" && "${up[@]}" "$mode" --jobs="$jobs"; then
    [[ "$action" != 'checksums' ]] || runuser -u postgres -- "$nb/pg_checksums" --enable -D "$nd" || cecho "WARNING: data checksums are still off" "$boldred"
    started=y
    systemctl reset-failed "postgresql-$n" 2>/dev/null
    systemctl start "postgresql-$n" && [[ "$(pgsql_sql "$n" 'show server_version_num')" = "$n"* ]] && rc=0
  fi
  if [[ "$rc" != 0 ]]; then
    systemctl stop "postgresql-$n" 2>/dev/null
    # a killed pg_upgrade leaves a server behind that systemctl does not know, and helper
    # processes that would stop the old server again
    pkill -KILL -u postgres -x pg_upgrade
    runuser -u postgres -- "/usr/pgsql-$o/bin/pg_ctl" -s -m fast -D "$od" stop 2>/dev/null
    runuser -u postgres -- "$nb/pg_ctl" -s -m fast -D "$nd" stop 2>/dev/null
    cecho "The upgrade to PostgreSQL $n failed. Logs: $nd/pg_upgrade_output.d/ and journalctl -u postgresql-$n" "$boldred"
    if [[ "$mode" = '--link' && "$started" = y ]]; then
      cecho "PostgreSQL $o can not be started again after a link upgrade. Fix the start of PostgreSQL $n, or restore your backup" "$boldred"
    else
      # link mode renames this file, the old data is still good as long as the new server never ran
      [[ ! -f "$od/global/pg_control.old" ]] || mv "$od/global/pg_control.old" "$od/global/pg_control"
      systemctl reset-failed "postgresql-$o" 2>/dev/null
      if systemctl start "postgresql-$o" && [[ "$(pgsql_sql "$o" 'select 1')" = 1 ]]; then
        cecho "PostgreSQL $o runs again with all its data" "$boldgreen"
      else
        cecho "PostgreSQL $o DOES NOT RUN. Its data is unchanged in $od. See: journalctl -u postgresql-$o" "$boldred"
      fi
    fi
    trap - INT HUP TERM PIPE
    return 1
  fi
  systemctl enable "postgresql-$n"
  systemctl disable "postgresql-$o"
  # downtime ends

  echo "The sites can use PostgreSQL $n again. Running the vacuumdb commands above now, delete_old_cluster.sh is not needed"
  if ((n >= 18)); then
    pgsql_run "$n" vacuumdb -q --all --analyze-in-stages --missing-stats-only && pgsql_run "$n" vacuumdb -q --all --analyze-only
  else
    pgsql_run "$n" vacuumdb -q --all --analyze-in-stages
  fi || cecho "WARNING: statistics are not complete. Run: vacuumdb --all --analyze-only as postgres" "$boldred"
  if [[ -f update_extensions.sql ]]; then
    if pgsql_run "$n" psql -Xq -v ON_ERROR_STOP=1 -d postgres -f /var/lib/pgsql/update_extensions.sql; then
      rm -f update_extensions.sql
    else
      cecho "WARNING: not all extensions were updated, see /var/lib/pgsql/update_extensions.sql" "$boldred"
    fi
  fi
  rm -f delete_old_cluster.sh

  echo
  echo "Settings in $nd/conf.d/90-custom.conf:"
  cat "$nd/conf.d/90-custom.conf"
  [[ ! -d "/etc/systemd/system/postgresql-$o.service.d" ]] || echo "Not carried over: /etc/systemd/system/postgresql-$o.service.d"
  pgsql_status
  cecho "PostgreSQL $o was upgraded to $(pgsql_sql "$n" 'show server_version')" "$boldgreen"
  [[ "$mode" = '--link' ]] || echo "To go back, without the changes made since now: systemctl disable --now postgresql-$n; systemctl enable --now postgresql-$o"
  echo "The old data stays in $od until you remove it with option 3"
  trap - INT HUP TERM PIPE
}

# Delete the data folder, and on request the packages, of a version that does not run
pgsql_remove_old() {
  local d v i=0 running list=() choice
  running=$(pgsql_running | xargs)
  [[ -n "$running" ]] || pgsql_stop "No PostgreSQL service runs. Start the version you use first" || return 1
  running=$(for v in $running; do readlink -f "/var/lib/pgsql/$v/data"; done)
  for d in /var/lib/pgsql/*/data /var/lib/pgsql/*/data.unused-*; do
    [[ -f "$d/PG_VERSION" && ! -L "$d" && ! -e "$d/postmaster.pid" ]] || continue
    ! grep -qxF "$(readlink -f "$d")" <<< "$running" || continue
    list+=("$d")
    echo "$((++i))). $d  version $(<"$d/PG_VERSION"), $(du -sh "$d" | cut -f1), last used $(date -r "$d/global/pg_control" +%F 2>/dev/null || date -r "$d" +%F)"
  done
  ((i)) || { echo "There is no old PostgreSQL data folder to remove"; return 0; }

  read -rep "Which folder do you want to delete? [ 1 - $i, Enter = none ]: " choice
  [[ "$choice" =~ ^[0-9]+$ ]] && ((choice >= 1 && choice <= i)) || { echo "Nothing was deleted"; return 0; }
  d=${list[choice - 1]}
  v=$(<"$d/PG_VERSION")
  cecho "This deletes $d for ever. Without it there is no way back to that data" "$boldred"
  read -rep "Type the version number $v to confirm: " choice
  [[ "$choice" = "$v" ]] || { echo "Nothing was deleted"; return 0; }
  [[ ! -e "$d/postmaster.pid" ]] || pgsql_stop "$d is in use" || return 1
  rm -rf "$d" || return 1
  echo "Deleted $d"

  # PHP needs one libpq.so.5, which libpq5 provides without any server version
  [[ "$d" = "/var/lib/pgsql/$v/data" ]] && rpm -q libpq5 "postgresql${v//./}-server" >/dev/null 2>&1 || return 0
  rpm -qa "postgresql${v//./}*" "*_${v//./}"
  read -rep "Remove these packages of PostgreSQL $v too? [y/n]: " choice
  [[ "$choice" != [yY] ]] || $YUMDNFBIN -y remove "postgresql${v//./}*" "*_${v//./}"
}
