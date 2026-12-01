#!/bin/bash
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
######################################################
# cmupdate
# written by George Liu (eva2000) centminmod.com
######################################################
# variables
MAINDIR='/etc/centminmod'
CM_INSTALLDIR='/usr/local/src/centminmod'
#############
# variables
#############
cmupdate_branchname='141.00beta01'
cmupdate_branchname_new=$cmupdate_branchname
DT=$(date +"%d%m%y-%H%M%S")
######################################################
# functions
#############
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"

if [ -f "${MAINDIR}/custom_config.inc" ]; then
    # default is at /etc/centminmod/custom_config.inc
    source "${MAINDIR}/custom_config.inc"
fi

if [[ "$FORCE_IPVFOUR" != [yY] ]]; then
  ipv_forceopt=""
  ipv_forceopt_wget=""
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
else
  ipv_forceopt='4'
  ipv_forceopt_wget=' -4'
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
fi

# Rebase-aware git sync wrapper. Prefers the canonical inc/git_sync.inc
# helper. If the helper is missing (first bootstrap after an upstream
# rebase), falls through to a 6-line panic stub that does the bare
# minimum to unstick. Full safety logic lives in inc/git_sync.inc only —
# do not add features to the panic stub.
_cmm_git_sync() {
  local branch="$1"
  local workdir="${2:-${CM_INSTALLDIR}}"
  if [ -r "${CM_INSTALLDIR}/inc/git_sync.inc" ]; then
    . "${CM_INSTALLDIR}/inc/git_sync.inc"
    _cmm_git_sync_impl "$branch" "$workdir"
    return $?
  fi
  cd "$workdir" || return 2
  git fetch origin "+refs/heads/${branch}:refs/remotes/origin/${branch}" || return 2
  git reset --hard "origin/$branch" || return 2
  chmod +x centmin.sh
  echo "RESULT: SUCCESS (panic-stub) — Centmin Mod synced. Run cmupdate again."
  return 0
}

fupdate() {
  branch_opt=$1
  if [[ "$branch_opt" = 'beta' ]]; then
    cmupdate_branchname=140.00beta01
    cmupdate_branchname_new=$cmupdate_branchname
  elif [[ "$branch_opt" = 'stable' ]]; then
    cmupdate_branchname=132.00stable
    cmupdate_branchname_new=$cmupdate_branchname
  fi

  CMUPDATE_GITCURLSTATUS=$(curl -${ipv_forceopt}sL --connect-timeout 20 -sI https://raw.githubusercontent.com/centminmod/centminmod/${cmupdate_branchname}/gitclean.txt | grep 'HTTP/' | awk '/200/ {print $2}')
    if [[ "$CMUPDATE_GITCURLSTATUS" = '200' ]]; then
      # an error page must not trigger the re-clone below, which drops local changes
      CHECK_GITCLEAN=$(curl -${ipv_forceopt}fsSL --connect-timeout 20 --max-time 30 https://raw.githubusercontent.com/centminmod/centminmod/${cmupdate_branchname}/gitclean.txt 2>/dev/null)
    else
      echo
      echo "Error: unable to connect to Github.com repo right now"
      echo "try again later"
      echo
      echo "if issue persists, report it on official Centmin Mod community"
      echo "https://community.centminmod.com/forums/install-upgrades-or-pre-install-questions.8/"
      exit 1
    fi
  if [[ -d "${CM_INSTALLDIR}/.git" ]]; then
    if [[ "$branch_opt" = 'beta' || "$branch_opt" = 'stable' ]]; then
      echo "Switching local code branch to $cmupdate_branchname_new"
      echo
      cd /usr/local/src
      mv centminmod centminmod-automoved-cmupdate
      git clone -b ${cmupdate_branchname_new} --depth=1 https://github.com/centminmod/centminmod.git centminmod
      if [[ "$?" -eq '0' ]]; then
        rm -rf centminmod-automoved-cmupdate
        echo
        echo "Completed. Fresh ${CM_INSTALLDIR} code base in place"
        echo "To run centmin.sh again, you need to change into directory: ${CM_INSTALLDIR}"
        echo "cd ${CM_INSTALLDIR}"
        echo
      else
        mv centminmod-automoved-cmupdate centminmod
        echo
        echo "Error: wasn't able to successfully update ${CM_INSTALLDIR} code base"
        echo "       restoring previous copy of ${CM_INSTALLDIR} code base"
      fi
    elif [[ "$CHECK_GITCLEAN" != 'yes' ]]; then
      echo
      echo "-------------------------------------"
      echo "Updating Centmin Mod code"
      echo "-------------------------------------"
      echo
      cd "${CM_INSTALLDIR}"
      git branch
      _cmm_git_sync "$cmupdate_branchname_new" "${CM_INSTALLDIR}"
      cmupdate_sync_rc=$?
      git log -1 --pretty=tformat:'Latest commit: %h (%ad)%n    %s' --date=short
      echo
      echo "-------------------------------------"
      if [ "$cmupdate_sync_rc" = 2 ]; then
        echo "Centmin Mod code update failed, see the messages above"
      else
        echo "Updated Centmin Mod code"
      fi
      echo "-------------------------------------"
      echo
    else
      echo
      echo "Detected Centmin Mod Github Remote Repo Changes"
      echo "setting up fresh ${CM_INSTALLDIR} code base to match"
      echo
      cd /usr/local/src
      mv centminmod centminmod-automoved-cmupdate
      git clone -b ${cmupdate_branchname_new} --depth=1 https://github.com/centminmod/centminmod.git centminmod
      if [[ "$?" -eq '0' ]]; then
        rm -rf centminmod-automoved-cmupdate
        echo
        echo "Completed. Fresh ${CM_INSTALLDIR} code base in place"
        echo "To run centmin.sh again, you need to change into directory: ${CM_INSTALLDIR}"
        echo "cd ${CM_INSTALLDIR}"
        echo
      else
        mv centminmod-automoved-cmupdate centminmod
        echo
        echo "Error: wasn't able to successfully update ${CM_INSTALLDIR} code base"
        echo "       restoring previous copy of ${CM_INSTALLDIR} code base"
      fi
    fi
  fi
  # replace a patched brotli rpm that Centmin Mod has withdrawn, see
  # tools/phpfpm-brotli.sh reconcile (quiet when there is nothing to do)
  if [ -f "${CM_INSTALLDIR}/tools/phpfpm-brotli.sh" ]; then
    bash "${CM_INSTALLDIR}/tools/phpfpm-brotli.sh" reconcile
  fi
  if [ -x "${CM_INSTALLDIR}/tools/cmm-security/cmsec.sh" ]; then
    cmsec_target="${CM_INSTALLDIR}/tools/cmm-security/cmsec.sh"
    cmsec_replace=1
    if [ -L /usr/bin/cmsec ]; then
      cmsec_current="$(readlink /usr/bin/cmsec 2>/dev/null)"
      if [ -e /usr/bin/cmsec ] && [ "$cmsec_current" = "$cmsec_target" ]; then
        cmsec_replace=0
      fi
    fi
    if [ "$cmsec_replace" -eq 1 ]; then
      rm -f /usr/bin/cmsec
      ln -s "$cmsec_target" /usr/bin/cmsec
      chmod +x /usr/bin/cmsec
    fi
    unset cmsec_target cmsec_replace cmsec_current
  fi
  # re-add the AUTOUPDATE_NGINX/AUTOUPDATE_PHP cron entry if it went missing
  if [ -f "${CM_INSTALLDIR}/tools/autoupdate.sh" ]; then
    bash "${CM_INSTALLDIR}/tools/autoupdate.sh" ensure cmupdate >/dev/null 2>&1
  fi
  # re-apply the tools/fail2ban.sh setup while FAIL2BAN_INSTALL='y' (a full
  # ensure: installs missing packages, restores a missing or changed managed
  # file, enables and starts fail2ban; does nothing while off). Problems are
  # logged to /var/log/centminmod-fail2ban.log
  if [ -f "${CM_INSTALLDIR}/tools/fail2ban.sh" ]; then
    bash "${CM_INSTALLDIR}/tools/fail2ban.sh" ensure cmupdate >/dev/null 2>&1
  fi
  # a failed git sync makes cmupdate exit 2
  if [ "${cmupdate_sync_rc:-0}" = 2 ]; then
    return 2
  fi
}

######################################################
# don't change the code under an unattended tools/autoupdate.sh build
if [[ "$CMM_AUTOUPDATE_RUN" != y && -f /var/run/centminmod-autoupdate.lock && ! -L /var/run/centminmod-autoupdate.lock ]] && [[ "$(stat -c '%u %a' /var/run/centminmod-autoupdate.lock 2>/dev/null)" = '0 600' ]] && ! flock -n -s /var/run/centminmod-autoupdate.lock -c true 2>/dev/null; then
  echo "An unattended tools/autoupdate.sh nginx/PHP-FPM/OS update is running."
  echo "Run cmupdate after it finishes, see: bash ${CM_INSTALLDIR}/tools/autoupdate.sh status"
  exit 1
fi

case "$1" in
  update )
    fupdate
    ;;
  update-stable )
    fupdate stable
    ;;
  update-beta )
    fupdate beta
    ;;
  * )
    fupdate
    exit
    ;;
esac

exit