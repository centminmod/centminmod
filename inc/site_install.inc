# Result of adding a site: menu 2, menu 22, nv, nvwp, centmin-cli.sh addvhost and addwpvhost.
# inc/nginx_addvhost.inc, inc/wpsetup.inc, tools/nv.sh and tools/nvwp.sh source this file.
#
# Exit status:
#   0   the site works and so does everything asked for with it
#   1   the site was not built. An existing site, the main hostname and an answer of no also end here
#   2   invalid request, no site was created or changed
#   74  everything works, only a log file is incomplete
#   75  the site works, but its SSL certificate, FTP user, PHP-FPM slot, page cache or https://
#       address is not as asked for, or nginx -t fails because of another file: fix that part, do not
#       add the site again
# After Ctrl+C the run cleans up and ends by that signal, so that a script that adds sites stops too.
#
# No run leaves a vhost file of its own that keeps nginx from starting: site_install_recover
#
# The last line a run prints:
#   INSTALL_RESULT host=NAME site=ok|failed app=ok|partial|failed|none tls=ok|failed|none
# app is WordPress, partial when it works without its PHP-FPM slot, page cache or https:// address.
# none means not asked for, or the run ended before it. Exit status 0 and 74 come with ok and none
# only. A failed FTP user has no field: it shows in the text and in the status.
#
# An installer sets these while it runs:
#   INSTALL_SITE  ok, failed or invalid (exit status 2)
#   INSTALL_APP   ok, failed or none
#   INSTALL_TLS   ok, failed or none
#   INSTALL_PART  ok, failed when WordPress works without its PHP-FPM slot, page cache or https://
#                 address, ftp when only the FTP user failed, nginx when another file breaks nginx -t
#   INSTALL_FTP   ok, none, nouser (not added) or nodb (added, but pure-pw mkdb failed)
#   INSTALL_LOG   failed when a log file could not be written
#   INSTALL_BUILT y once the domain folder is made (site_install_begin)
#   INSTALL_NGINX stopped while nv restarts nginx
#   INSTALL_LAST  failed when nginx -t fails at the end of the run

# run an installer function in its own shell, so that every way out ends with the result line and a
# true status: return, exit or a signal. A closed terminal leaves nowhere to show the line
site_install_run() {
  (
    INSTALL_SITE=failed INSTALL_APP=none INSTALL_TLS=none INSTALL_FTP=none
    INSTALL_PART=ok INSTALL_LOG=ok INSTALL_DONE=n INSTALL_BUILT=n INSTALL_NGINX='' INSTALL_LAST=ok
    INSTALL_KEEP=n INSTALL_SIGNAL=''
    # removed or shown at the end, so never taken from the caller's environment
    ssl_tmp='' DB='' wp_missing='' wp_reload_rc=''
    trap site_install_end EXIT
    trap 'INSTALL_SIGNAL=INT; exit 1' INT
    trap 'INSTALL_SIGNAL=HUP; exit 1' HUP
    trap 'INSTALL_SIGNAL=TERM; exit 1' TERM
    # tee can end first
    trap 'INSTALL_SIGNAL=PIPE; exit 1' PIPE
    "$@"
    INSTALL_DONE=y
    # the certificate order and the include changes came after the first test. Here and not in
    # site_install_end, where Ctrl+C has no effect
    [[ "$INSTALL_SITE" != ok ]] || site_install_nginx_test >/dev/null || INSTALL_LAST=failed
  )
  site_install_status "$?" 0
}

site_install_end() {
  local code=0
  # the work below also has to finish after Ctrl+C, and when tee is gone
  trap '' INT HUP TERM PIPE
  # tee has ended: show the rest on the terminal itself
  if [[ "$INSTALL_SIGNAL" = INT || "$INSTALL_SIGNAL" = PIPE ]] && { : > /dev/tty; } 2>/dev/null; then exec > /dev/tty 2>&1; fi
  [[ -z "$ssl_tmp" ]] || rm -rf "$ssl_tmp"
  if [[ "$INSTALL_SITE" = invalid ]]; then
    INSTALL_SITE=failed
    code=2
  elif [[ "$INSTALL_DONE" != y || "$INSTALL_SITE" != ok ]]; then
    INSTALL_SITE=failed
    code=1
    [[ "$INSTALL_BUILT" != y ]] || site_install_recover
  elif [[ "$INSTALL_LAST" = failed ]] && ! site_install_recover; then
    INSTALL_SITE=failed
    code=1
  elif [[ "$INSTALL_APP" = failed ]]; then
    code=1
  elif [[ "$INSTALL_TLS" = failed || "$INSTALL_PART" != ok ]]; then
    code=75
    echo
    echo "$vhostname works, but not everything asked for does: see the messages above."
    echo "Fix that part, do not add the site again."
  elif [[ "$INSTALL_LOG" = failed ]]; then
    code=74
  fi
  if [[ "$INSTALL_APP" = ok && "$INSTALL_DONE" != y ]]; then
    INSTALL_APP=failed
  elif [[ "$INSTALL_APP" = ok && "$INSTALL_PART" = failed ]]; then
    INSTALL_APP=partial
  fi
  [[ "$INSTALL_BUILT" != y || "$INSTALL_KEEP" = y ]] || rm -f "/home/nginx/domains/$vhostname/.site_install"
  site_install_line "$INSTALL_SITE" "$INSTALL_APP" "$INSTALL_TLS"
  if [[ -n "$INSTALL_SIGNAL" ]]; then
    trap - "$INSTALL_SIGNAL"
    kill -s "$INSTALL_SIGNAL" "$BASHPID"
  fi
  exit "$code"
}

# the empty line takes the colour reset that cecho prints after its text
site_install_line() {
  local host=${vhostname:-${CMWP_DOMAIN:-none}}
  printf '\nINSTALL_RESULT host=%s site=%s app=%s tls=%s\n' "${host//[^[:alnum:]._-]/_}" "$1" "$2" "$3"
}

# end nv or nvwp with a request that is not valid, before the installer starts
site_install_invalid() {
  site_install_line failed none none
  exit 2
}

# for a question that repeats until its answer is good: at the end of input it would repeat for ever,
# and fill the disk with its log
site_install_no_input() {
  echo
  echo "Error: no more input, and the last answer was not accepted"
  INSTALL_SITE=invalid
  exit 2
}

# site_install_status "${PIPESTATUS[@]}" right after: { site_install_run ...; } 2>&1 | tee log
site_install_status() {
  local code=$1
  # Ctrl+C at the very end, when the run itself did not stop for it: tee did
  if [[ "$2" = 130 ]]; then
    trap - INT
    kill -s INT "$BASHPID"
  fi
  # ended by a signal
  [[ "$code" =~ ^(0|1|2|74|75)$ ]] || code=1
  if [[ "$2" != 0 ]]; then
    echo "The setup log is incomplete, tee exited with status $2. The result line above still counts." >&2
    [[ "$code" != 0 ]] || code=74
  fi
  return "$code"
}

# nginx -t, again for up to 8 seconds while it fails: another run can have a site half written.
# With a time limit, as nginx -t waits for name servers that do not answer
site_install_nginx_test() {
  local n rc test
  for n in 1 2 3 4 5; do
    test=$(timeout 20 nginx -t 2>&1)
    rc=$?
    [[ "$rc" = 0 || "$rc" = 124 || "$n" = 5 ]] && break
    sleep 2
  done
  echo "$test"
  [[ "$rc" != 124 ]] || echo "nginx -t did not finish in 20 seconds"
  return "$rc"
}

# for site_install_recover: can nginx run with the files as they are now? With its own status: a plain
# return in a trap gives the one from before the trap
site_install_nginx_ok() {
  local rc
  timeout 10 nginx -t 2>&1
  rc=$?
  if [[ "$rc" = 0 && "$INSTALL_NGINX" = stopped ]] && ! site_install_nginx_start; then
    echo "nginx: [emerg] nginx -t passes, but nginx does not start, see systemctl status nginx"
    rc=1
  fi
  return "$rc"
}

# the lines of an nginx -t output that say what is wrong, with file and line
site_install_emerg() {
  printf '%s\n' "$1" | grep -a emerg || printf '%s\n' "$1"
}

# nginx -t fails, or nv could not start nginx. When the vhost files of this run are the cause, every site
# would be down after the next restart: move them aside and return 1. Otherwise they stay as they are.
# site_install_begin made sure that there were none before
site_install_recover() {
  local conf=/usr/local/nginx/conf/conf.d/$vhostname f to n rc moved=() before after own=n
  before=$(site_install_nginx_ok)
  rc=$?
  if [[ "$rc" != 0 && "$rc" != 124 ]]; then
    for f in "$conf.conf" "$conf.ssl.conf"; do
      [[ -e "$f" ]] || continue
      to=$f.failed n=1
      while [[ -e "$to" ]]; do to=$f.failed.$((n++)); done
      mv "$f" "$to" && moved+=("$f" "$to")
    done
    after=$(site_install_nginx_ok)
    rc=$?
    # two errors: the first one was in a file of this run
    before=$(site_install_emerg "$before")
    [[ "$before" != *"/$vhostname/"* && "$before" != *"/$vhostname.conf"* && "$before" != *"/$vhostname.ssl.conf"* ]] || own=y
    if [[ "$rc" = 0 || "$own" = y ]] && (( ${#moved[@]} )); then
      echo
      cecho "FAILED: nginx can not start with the vhost files of $vhostname. They were moved aside:" $boldyellow
      for (( n = 1; n < ${#moved[@]}; n += 2 )); do echo " ${moved[n]}"; done
      if [[ "$rc" = 0 ]]; then
        if service nginx reload >/dev/null 2>&1; then
          cecho "nginx -t passes again and nginx runs without $vhostname" $boldyellow
        else
          cecho "nginx -t passes again without $vhostname, but nginx could not be reloaded. Check it with: service nginx status" $boldyellow
        fi
      else
        cecho "nginx -t still fails because of another file. No site works after the next restart until this is fixed:" $boldyellow
        site_install_emerg "$after"
      fi
      site_install_leftovers
      return 1
    fi
    for (( n = 0; n < ${#moved[@]}; n += 2 )); do mv "${moved[n+1]}" "${moved[n]}"; done
  fi
  if [[ "$rc" != 0 ]]; then
    echo
    if [[ "$rc" = 124 ]]; then
      cecho "nginx -t did not finish in 10 seconds. The vhost files of $vhostname are in place" $boldyellow
    else
      cecho "nginx fails without $vhostname too, so another file or program is the cause. No site works after the next restart until this is fixed:" $boldyellow
      site_install_emerg "$after"
    fi
    [[ "$INSTALL_DONE" != y ]] || cecho "After that, load $vhostname with: nginx -t && service nginx reload" $boldyellow
    [[ "$INSTALL_PART" != ok ]] || INSTALL_PART=nginx
  fi
  [[ "$INSTALL_DONE" = y ]] || site_install_leftovers
  return 0
}

# also when systemd refuses more starts after too many in a short time
site_install_nginx_start() {
  systemctl reset-failed nginx >/dev/null 2>&1
  service nginx start >/dev/null 2>&1
}

# what an unfinished site leaves behind
site_install_leftovers() {
  local conf=/usr/local/nginx/conf f cron=(-e "/$vhostname/wp-cron.php" -e "\"$vhostname cacheenabler cron" -e "/wp_updater_$vhostname.sh ")
  INSTALL_KEEP=y
  echo
  cecho "Commands to remove what is left of $vhostname, before you add it again" $boldwhite
  [[ ! -f "/root/tools/wp_uninstall_$vhostname.sh" ]] || echo " /root/tools/wp_uninstall_$vhostname.sh"
  for f in "$conf/conf.d/$vhostname.conf" "$conf/conf.d/$vhostname".conf.failed* "$conf/conf.d/$vhostname.ssl.conf" \
    "$conf/conf.d/$vhostname".ssl.conf.failed* "$conf/ssl/$vhostname" "$conf/ssl/cloudflare/$vhostname" \
    "$conf/autoprotect/$vhostname" "$conf/wpincludes/$vhostname" "$conf/pre-staticfiles-local-$vhostname.conf" "/home/nginx/domains/$vhostname"; do
    [[ ! -e "$f" ]] || echo " rm -rf $f"
  done
  [[ "$INSTALL_FTP" != ok && "$INSTALL_FTP" != nodb ]] || echo " pure-pw userdel $ftpuser && pure-pw mkdb"
  [[ -z "$DB" ]] || echo " ${ALIAS_MYSQLADMIN} drop $DB"
  ! crontab -l 2>/dev/null | grep -qF "${cron[@]}" || echo " crontab -l | grep -vF -e '${cron[1]}' -e '${cron[3]}' -e '${cron[5]}' | crontab -"
  echo " nginx -t && service nginx reload"
}

# put $vhostname in the form that Nginx compares: lower case, and xn-- for an internationalized name.
# Fails for what is not a domain name
site_install_name() {
  local name=$vhostname ascii='' tool label='[a-z0-9_]([a-z0-9_-]{0,61}[a-z0-9_])?'
  if printf '%s' "$name" | LC_ALL=C grep -q '[^ -~]'; then
    ascii=$(printf '%s\n' "$name" | CHARSET=UTF-8 idn 2>/dev/null)
    for tool in python3 /usr/libexec/platform-python; do
      [[ -z "$ascii" ]] || break
      ascii=$(printf '%s' "$name" | "$tool" -I -c 'import sys; print(sys.stdin.buffer.read().decode("utf-8").encode("idna").decode())' 2>/dev/null)
    done
    name=${ascii:-$name}
  fi
  name=${name,,}
  # without idn and python an internationalized name stays as it is: letters outside ASCII count as x
  [[ ${#name} -le 253 && "$name" != *$'\n'* ]] || return 1
  printf '%s\n' "$name" | LC_ALL=C tr '\200-\377' x | LC_ALL=C grep -Eqx "$label([.]$label)*" || return 1
  # nginx reads _ as any other name, and a vhost for 127.0.0.1 takes the requests that the server sends to
  # itself, for example to check nginx after an update. Another IP address can be a server in a local network
  [[ "$name" != _ && ! "$name" =~ ^127([.][0-9]+)+$ ]] || return 1
  vhostname=$name
}

# the name is taken: say so when that site is not finished. site_install_begin wrote the process number
# and the time, and a run that ended well removed them
site_install_unfinished() {
  local dir=/home/nginx/domains/$vhostname conf=/usr/local/nginx/conf/conf.d/$vhostname pid when
  if [[ -f "$dir/.site_install" ]]; then
    read -r pid when < "$dir/.site_install"
    if [[ "$pid" =~ ^[0-9]+$ ]] && grep -qsE 'nv|centmin' "/proc/$pid/cmdline"; then
      echo "Another run is adding $vhostname at this moment, process $pid"
    else
      echo "An earlier run ended before $vhostname was finished, started ${when//[^0-9: -]/}. Unless somebody finished it by hand:"
      site_install_leftovers
    fi
  elif [[ -d "$dir" && -z "$(ls -A "$dir")" && ! -e "$conf.conf" && ! -e "$conf.ssl.conf" ]]; then
    echo "The folder is empty and has no vhost. Remove it, then add $vhostname again:"
    echo " rmdir $dir"
  fi
}

# end the run when the site can not be added. Nothing was changed for it yet
site_install_refuse() {
  local f name found=() test
  if ! site_install_name; then
    echo "Error: '$vhostname' is not a domain name"
    INSTALL_SITE=invalid
    exit 2
  fi
  # a vhost without a folder is a site too, and older ones can have capitals in their name
  for f in /home/nginx/domains/* /usr/local/nginx/conf/conf.d/*.conf; do
    name=${f##*/}
    case $f in
      /home/*) [[ "${name,,}" != "$vhostname" ]] || found+=("$f") ;;
      *) [[ "${name,,}" != "$vhostname.conf" && "${name,,}" != "$vhostname.ssl.conf" ]] || found+=("$f") ;;
    esac
  done
  if (( ${#found[@]} )); then
    echo ""
    cecho "-------------------------------------------------------------" $boldyellow
    cecho "vhost for $vhostname already exists" $boldwhite
    for f in "${found[@]}"; do cecho "$f already exists" $boldwhite; done
    cecho "-------------------------------------------------------------" $boldyellow
    echo ""
    site_install_unfinished
    exit 1
  fi
  if ! test=$(site_install_nginx_test); then
    echo
    cecho "FAILED: nginx -t fails already, before anything was changed for $vhostname:" $boldyellow
    echo "$test"
    cecho "Fix this first, then add $vhostname. nginx can not restart like this, for any site" $boldyellow
    exit 1
  fi
}

# right before the first change for the site: claim its name
site_install_begin() {
  local dir protect
  site_install_refuse
  dir=/home/nginx/domains/$vhostname protect=/usr/local/nginx/conf/autoprotect/$vhostname
  mkdir -p /home/nginx/domains
  # one step, so only one of two runs with the same name goes on
  if ! mkdir -m 750 "$dir"; then
    sleep 1
    site_install_refuse
    echo "FAILED: $dir could not be made"
    exit 1
  fi
  INSTALL_BUILT=y
  echo "$BASHPID $(date '+%Y-%m-%d %H:%M:%S')" > "$dir/.site_install"
  # the vhost includes this file, and tools/autoprotect.sh writes it much later. Without it nginx -t
  # fails for the whole server in between
  mkdir -p "$protect"
  [[ -e "$protect/autoprotect-$vhostname.conf" ]] || : > "$protect/autoprotect-$vhostname.conf"
}

# site_install_ftppass <length>: a random password, also when pwgen could not be installed
site_install_ftppass() {
  pwgen -1cnys "$1" 2>/dev/null || openssl rand -base64 "$1" | tr -dc 'a-zA-Z0-9'
}

# add the FTP user $ftpuser with the password $ftppass
site_install_ftp() {
  INSTALL_FTP=nouser
  # pure-pw accepts an empty password, and then anybody can log in to the site's files
  if [[ -n "$ftppass" ]] && printf '%s\n' "$ftppass" "$ftppass" | pure-pw useradd "$ftpuser" -u "$PUREUSER" -g "$PUREGROUP" -d "/home/nginx/domains/$vhostname"; then
    INSTALL_FTP=nodb
    pure-pw mkdb && INSTALL_FTP=ok
  fi
  [[ "$INSTALL_FTP" = ok ]] || INSTALL_PART=ftp
}

# in place of the FTP username and password created lines
site_install_ftp_failed() {
  cecho "-------------------------------------------------------------" $boldyellow
  if [[ "$INSTALL_FTP" = nodb ]]; then
    cecho "FTP username for $vhostname FAILED: $ftpuser was added, but Pure-FTPd does not know it until this command works:" $boldyellow
    cecho "pure-pw mkdb" $boldyellow
    return
  fi
  cecho "FTP username for $vhostname FAILED: $ftpuser was not added, see the messages above. The name can be in use already" $boldyellow
  cecho "An FTP password shown above does not work for this site. Add an FTP user with a new name:" $boldyellow
  cecho "pure-pw useradd NEWNAME -u $PUREUSER -g $PUREGROUP -d /home/nginx/domains/$vhostname && pure-pw mkdb" $boldyellow
}

# site_install_check <SSL answer>: after INSTALL_SITE was set from the nginx reload and nginx -t
site_install_check() {
  local f files=("$vhostname.conf")
  INSTALL_TLS=none
  case $1 in
    [yY]|ydle) INSTALL_TLS=ok files+=("$vhostname.ssl.conf") ;;
    yd) INSTALL_TLS=ok files=("$vhostname.ssl.conf") ;;
    # failed until addons/acmetool.sh reports a certificate
    le|led|lelive|lelived) INSTALL_TLS=failed files+=("$vhostname.ssl.conf") ;;
  esac
  # nginx -t accepts the missing or empty vhost file that a full disk leaves
  for f in "${files[@]}"; do
    [[ ! -f "/usr/local/nginx/conf/conf.d/$f" || ! -s "/usr/local/nginx/conf/conf.d/$f" ]] || continue
    echo "/usr/local/nginx/conf/conf.d/$f is missing or empty"
    INSTALL_SITE=failed
  done
  if [[ ! -d "/home/nginx/domains/$vhostname/public" ]]; then
    echo "/home/nginx/domains/$vhostname/public is missing"
    INSTALL_SITE=failed
  fi
  if [[ "$INSTALL_SITE" != ok ]]; then
    [[ "$INSTALL_TLS" = none ]] || INSTALL_TLS=failed
    cecho "FAILED: nginx does not serve $vhostname, see the messages above" $boldyellow
  fi
}

# site_install_tls_failed <SSL answer> <acmetool.sh path> [wp]: in place of the vhost ssl created line
site_install_tls_failed() {
  local arg=''
  case $1 in
    le) arg=${3:+wptest} ;;
    led) arg=${3:+wptest}d ;;
    lelive) arg=${3}live ;;
    lelived) arg=${3}lived ;;
  esac
  if [[ "$INSTALL_SITE" != ok || "$INSTALL_APP" = failed ]]; then
    cecho "vhost ssl for $vhostname FAILED: the site setup failed before it" $boldyellow
    return
  elif [[ "$LETSENCRYPT_DETECT" != [yY] ]]; then
    cecho "vhost ssl for $vhostname FAILED: LETSENCRYPT_DETECT='y' is not set, no Letsencrypt SSL certificate was ordered" $boldyellow
  elif [[ ! -f "$2" ]]; then
    cecho "vhost ssl for $vhostname FAILED: $2 is missing, no Letsencrypt SSL certificate was ordered" $boldyellow
  else
    cecho "vhost ssl for $vhostname FAILED: the Letsencrypt SSL certificate order failed, see the messages above" $boldyellow
  fi
  cecho "https://$vhostname has a self-signed SSL certificate until this command works:" $boldyellow
  cecho "$2 issue $vhostname${arg:+ $arg}" $boldyellow
}
