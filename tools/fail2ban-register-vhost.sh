#!/bin/bash
####################################################################
# Register a newly created Centmin Mod nginx vhost's logs with fail2ban.
# Called with the vhost name after vhost creation (centmin.sh menu 2 and
# 22, nv.sh, nvwp.sh) while fail2ban is running.
#
# fail2ban set up by tools/fail2ban.sh: its jails read
# /home/nginx/domains/*/log/error.log, a glob fail2ban expands when a jail
# loads. Reloading each jail that reads vhost logs picks up the new vhost
# without restarting fail2ban, and keeps current bans. The vhost's error
# log is then checked to be monitored.
#
# Older installs from https://github.com/centminmod/centminmod-fail2ban
# are restarted as before.
####################################################################
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''

vhost="$1"
F2B_MARKER='# Managed by Centmin Mod tools/fail2ban.sh'
F2B_JAILCONF='/etc/fail2ban/jail.d/centminmod.conf'
# jails tools/fail2ban.sh configures on the vhost error logs
F2B_VHOST_JAILS='nginx-limit-req nginx-http-auth'

systemctl is-active --quiet fail2ban || exit 0

# monitored LOGFILE JAIL: is LOGFILE in the jail's current file list
monitored() {
  fail2ban-client get "$2" logpath 2>/dev/null | awk -v f="$1" '{ sub(/^[|`]- /, "") } $0 == f { found = 1 } END { exit !found }'
}

if [ -f "$F2B_JAILCONF" ] && grep -qF "$F2B_MARKER" "$F2B_JAILCONF"; then
  echo
  if ! out=$(fail2ban-client -t 2>&1); then
    echo "fail2ban config test failed, ${vhost} logs not registered:"
    echo "$out" | tail -3
    echo
    exit 0
  fi
  reloaded=''
  for jail in $(fail2ban-client status 2>/dev/null | sed -n 's/.*Jail list:[[:space:]]*//p' | tr ',' ' '); do
    case " $F2B_VHOST_JAILS " in
      *" $jail "*) ;;
      *) fail2ban-client get "$jail" logpath 2>/dev/null | grep -q '/home/nginx/domains/' || continue ;;
    esac
    if fail2ban-client reload "$jail" >/dev/null 2>&1; then
      reloaded="$reloaded $jail"
    else
      echo "fail2ban: reloading jail $jail failed, see /var/log/fail2ban.log"
    fi
  done
  if [ -z "$reloaded" ]; then
    echo "fail2ban: no running jail reads nginx vhost logs, nothing to register"
  elif [ -n "$vhost" ]; then
    elog="/home/nginx/domains/${vhost}/log/error.log"
    for jail in $reloaded; do
      if monitored "$elog" "$jail"; then
        echo "fail2ban: $elog monitored by jail $jail (reloaded, current bans kept)"
      else
        echo "fail2ban: $elog is not monitored by jail $jail yet. If the file did not"
        echo "  exist yet, run once nginx has written to it: fail2ban-client reload $jail"
      fi
    done
  else
    echo "fail2ban: reloaded jail(s):$reloaded"
  fi
  echo
elif [ -f /etc/fail2ban/filter.d/nginx-common-main.conf ]; then
  # older centminmod-fail2ban install
  systemctl restart fail2ban >/dev/null 2>&1
  echo
  echo "Fail2ban service restarted"
  echo "${vhost} vhost logpaths registered with Fail2ban"
  echo
fi
exit 0
