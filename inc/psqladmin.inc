#!/bin/bash
# shellcheck source=/dev/null
# shellcheck disable=SC2154
#######################################################################################
# PostgreSQL Admin Sub Menu
# File: /inc/psqladmin.inc
# Modeled on /inc/mysqladmin.inc pattern
#######################################################################################

pgsql_confirm_and_execute() {
  local perm_func=$1
  local action_func=$2

  while true; do
    read -rp "Do you want to proceed with this option? [y/n]: " confirm || return
    if [[ "$confirm" =~ ^[Yy]$ ]]; then
      $perm_func
      $action_func
      pgsql_cleanup
      echo
      read -rep "Press [Enter] to continue..."
      return
    elif [[ "$confirm" =~ ^[Nn]$ ]]; then
      return
    else
      echo "Invalid input. Please enter 'y' or 'n'."
    fi
  done
}

pgsql_admin_menu() {
  while true; do
    clear
    cecho "----------------------------------------------------------------" "$boldyellow"
    echo " PostgreSQL User Database Management Sub Menu"
    cecho "----------------------------------------------------------------" "$boldyellow"
    cecho "1). Create PostgreSQL Role and Database" "$boldgreen"
    cecho "2). Add Database to Existing Role" "$boldgreen"
    cecho "3). Change PostgreSQL Role Password" "$boldgreen"
    cecho "4). Delete PostgreSQL Role" "$boldgreen"
    cecho "5). Show Grants for PostgreSQL Role" "$boldgreen"
    cecho "6). List All Databases and Roles" "$boldgreen"
    cecho "7). Delete PostgreSQL Database" "$boldgreen"
    cecho "8). Back to PostgreSQL Menu" "$boldgreen"
    cecho "----------------------------------------------------------------" "$boldyellow"
    read -rp "Enter option [ 1 - 8 ]: " pgsql_admin_option || return

    case $pgsql_admin_option in
      1)
        centminlog
        {
          pgsql_confirm_and_execute pgsqlperm create_pgsql_role_and_db
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_create_role_db.log"
        ;;
      2)
        centminlog
        {
          pgsql_confirm_and_execute pgsqlperm add_db_to_existing_role
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_add_db.log"
        ;;
      3)
        centminlog
        {
          pgsql_confirm_and_execute pgsqlperm change_role_password
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_change_password.log"
        ;;
      4)
        centminlog
        {
          pgsql_confirm_and_execute pgsqlperm delete_role
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_delete_role.log"
        ;;
      5)
        centminlog
        {
          pgsql_confirm_and_execute pgsqlperm list_role_grants
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_list_grants.log"
        ;;
      6)
        centminlog
        {
          pgsql_confirm_and_execute pgsqlperm list_databases_and_roles
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_list_all.log"
        ;;
      7)
        centminlog
        {
          pgsql_confirm_and_execute pgsqlperm delete_database
        } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_$(date +%d%m%y-%H%M%S)_postgresql_delete_db.log"
        ;;
      8) return ;;
      *) echo "Invalid option, please try again." ;;
    esac
  done
}

# Input validation: PostgreSQL identifier (role name, database name)
# psql quotes the names, so my-app and o'brien are fine. PostgreSQL cuts names at 63 bytes
validate_pg_identifier() {
  local LC_ALL=C
  [[ -n "$1" && "${#1}" -le 63 ]] && return 0
  cecho "Error: Names must have 1 to 63 characters. Aborting." "$boldred"
  return 1
}

pgsqlperm() {
  cecho "--------------------------------------------------------------" "$boldyellow"
  cecho "PostgreSQL Admin" "$boldgreen"
  cecho "--------------------------------------------------------------" "$boldyellow"

  # Check for postgres superuser access via peer authentication
  if (cd / && sudo -u postgres psql -X -c '\q') 2>/dev/null; then
    PGSQL_AUTH="peer"
    echo "Using peer authentication as postgres user"
  else
    # Use -sp for silent password input (security best practice)
    read -rsp " Enter PostgreSQL superuser password: " pgpass
    echo  # newline after silent input
    export PGPASSWORD="$pgpass"
    PGSQL_AUTH="password"
  fi

  cecho "--------------------------------------------------------------" "$boldyellow"
  echo ""
}

# Clear PGPASSWORD after operations (called by pgsql_confirm_and_execute)
pgsql_cleanup() {
  if [[ -n "$PGPASSWORD" ]]; then
    unset PGPASSWORD
  fi
}

# Run psql as the postgres superuser and stop at the first error. Pass SQL on stdin
# and names with -v, then use them as :"name" (identifier) or :'name' (string)
pgsql_admin_psql() {
  if [[ "$PGSQL_AUTH" = "peer" ]]; then
    (cd / && sudo -u postgres psql -X -v ON_ERROR_STOP=1 "$@")
  else
    psql -X -h localhost -U postgres -v ON_ERROR_STOP=1 "$@"
  fi
}

# By default every role can connect to every database, so only the owner keeps access
pgsql_create_db() {
  pgsql_admin_psql -v r="$1" -v d="$2" <<'EOF'
CREATE DATABASE :"d" OWNER :"r";
REVOKE CONNECT, TEMPORARY ON DATABASE :"d" FROM PUBLIC;
EOF
}

# \password asks on the terminal and sends a hash, so the password never shows in ps or logs.
# An empty one removes the password of the role without an error
pgsql_set_password() {
  pgsql_admin_psql -c "\\password \"${1//\"/\"\"}\"" || return 1
  [[ "$(pgsql_admin_psql -Atq -v r="$1" <<< "SELECT count(rolpassword) FROM pg_authid WHERE rolname = :'r';")" = 1 ]] || {
    cecho "Error: The password was empty, role '$1' has no password now" "$boldred"
    return 1
  }
}

create_pgsql_role_and_db() {
  local newrole dbname
  cecho "--------------------------------------------------------------" "$boldyellow"
  cecho "Create PostgreSQL Role and Database" "$boldgreen"
  cecho "--------------------------------------------------------------" "$boldyellow"

  read -rep "Enter new role name: " newrole
  read -rep "Enter database name: " dbname
  validate_pg_identifier "$newrole" && validate_pg_identifier "$dbname" || return

  if ! pgsql_admin_psql -v r="$newrole" <<< 'CREATE ROLE :"r" LOGIN;'; then
    cecho "Error: Role '$newrole' was not created, nothing was changed" "$boldred"
  elif ! pgsql_create_db "$newrole" "$dbname"; then
    cecho "Error: Role '$newrole' now exists, but its database is not ready. See the error above" "$boldred"
    echo "Use option 2 to add a database to the role and option 3 to set its password"
  elif ! pgsql_set_password "$newrole"; then
    cecho "Error: Role '$newrole' and database '$dbname' now exist, but the role has no password" "$boldred"
    echo "Use option 3 to set it"
  else
    cecho "Ok: Role '$newrole' and database '$dbname' created successfully" "$boldgreen"
    echo ""
    echo "Connection string:"
    echo "postgresql://${newrole}:<password>@localhost:5432/${dbname}"
    echo "(Password hidden for security)"
  fi
}

list_databases_and_roles() {
  cecho "--------------------------------------------------------------" "$boldyellow"
  cecho "List PostgreSQL Databases and Roles" "$boldgreen"
  cecho "--------------------------------------------------------------" "$boldyellow"

  echo ""
  echo "=== PostgreSQL Databases ==="
  pgsql_admin_psql -c "\l"

  echo ""
  echo "=== PostgreSQL Roles ==="
  pgsql_admin_psql -c "\du"
}

change_role_password() {
  local rolename
  cecho "--------------------------------------------------------------" "$boldyellow"
  cecho "Change PostgreSQL Role Password" "$boldgreen"
  cecho "--------------------------------------------------------------" "$boldyellow"

  read -rep "Enter role name: " rolename
  validate_pg_identifier "$rolename" || return

  if pgsql_set_password "$rolename"; then
    cecho "Ok: Password for role '$rolename' changed successfully" "$boldgreen"
  else
    cecho "Error: Changing password was unsuccessful" "$boldred"
  fi
}

delete_role() {
  local rolename confirm_role
  cecho "--------------------------------------------------------------" "$boldyellow"
  cecho "Delete PostgreSQL Role" "$boldgreen"
  cecho "--------------------------------------------------------------" "$boldyellow"
  echo "WARNING: This will permanently delete the role!"
  echo

  read -rep "Enter role name to delete: " rolename
  validate_pg_identifier "$rolename" || return

  cecho "Are you sure you want to delete role '$rolename'?" "$boldred"
  read -rep "Type the role name again to confirm: " confirm_role

  if [[ "$rolename" != "$confirm_role" ]]; then
    cecho "Error: Role names do not match. Aborting." "$boldred"
    return
  fi

  if pgsql_admin_psql -v r="$rolename" <<< 'DROP ROLE :"r";'; then
    cecho "Ok: Role '$rolename' deleted successfully" "$boldgreen"
  else
    cecho "Error: Deleting role was unsuccessful" "$boldred"
    echo "A role that owns databases or tables cannot be deleted. Delete its databases first (option 7)"
  fi
}

delete_database() {
  local dbname confirm_db
  cecho "--------------------------------------------------------------" "$boldyellow"
  cecho "Delete PostgreSQL Database" "$boldgreen"
  cecho "--------------------------------------------------------------" "$boldyellow"
  echo "WARNING: Ensure you have a backup before deletion!"
  echo

  read -rep "Enter database name to delete: " dbname
  validate_pg_identifier "$dbname" || return

  cecho "Are you sure you want to delete database '$dbname'?" "$boldred"
  read -rep "Type the database name again to confirm: " confirm_db

  if [[ "$dbname" != "$confirm_db" ]]; then
    cecho "Error: Database names do not match. Aborting." "$boldred"
    return
  fi

  if pgsql_admin_psql -v d="$dbname" <<< 'DROP DATABASE :"d";'; then
    cecho "Ok: Database '$dbname' deleted successfully" "$boldgreen"
  else
    cecho "Error: Deleting database was unsuccessful" "$boldred"
  fi
}

list_role_grants() {
  local rolename
  cecho "--------------------------------------------------------------" "$boldyellow"
  cecho "Show Grants for PostgreSQL Role" "$boldgreen"
  cecho "--------------------------------------------------------------" "$boldyellow"

  read -rep "Enter role name: " rolename
  validate_pg_identifier "$rolename" || return

  echo ""
  echo "=== Database Privileges for '$rolename' ==="
  pgsql_admin_psql -v r="$rolename" <<'EOF'
SELECT datname, has_database_privilege(:'r', datname, 'CONNECT') as connect, has_database_privilege(:'r', datname, 'CREATE') as create FROM pg_database WHERE datistemplate = false;
EOF
}

add_db_to_existing_role() {
  local rolename dbname
  cecho "--------------------------------------------------------------" "$boldyellow"
  cecho "Add Database to Existing PostgreSQL Role" "$boldgreen"
  cecho "--------------------------------------------------------------" "$boldyellow"

  read -rep "Enter existing role name: " rolename
  read -rep "Enter new database name: " dbname
  validate_pg_identifier "$rolename" && validate_pg_identifier "$dbname" || return

  if pgsql_create_db "$rolename" "$dbname"; then
    cecho "Ok: Database '$dbname' created and assigned to role '$rolename'" "$boldgreen"
  else
    cecho "Error: Creating database was unsuccessful" "$boldred"
  fi
}
