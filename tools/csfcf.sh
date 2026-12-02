#!/bin/bash
export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"
###############################
# written by George Liu (eva2000)
# centminmod.com
###############################
CFIPLOG='/root/cfips.txt'
CFIP6LOG='/root/cfips6.txt'
CFIPNGINXLOG='/root/cfnginxlog.log'
CFIPCSFLOG='/root/csf_log.log'
CFINCLUDEFILE='/usr/local/nginx/conf/cloudflare.conf'
CFINCLUDEFILE_APACHE='/etc/httpd/conf/extra/httpd-includes-remoteip.conf'
CURL_TIMEOUTS='--max-time 20 --connect-timeout 20'
FORCE_IPVFOUR='y' # curl/wget commands through script force IPv4
###############################
if [ ! -f /usr/bin/curl ]; then
	echo "Installing curl please wait..."
	yum -y -q install curl
fi
if [ ! -f /usr/bin/ipcalc ]; then
	echo "Installing ipcalc please wait..."
	yum -y -q install ipcalc
fi
###############################
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"

shopt -s expand_aliases
for g in "" e f; do
    alias ${g}grep="LC_ALL=C ${g}grep"  # speed-up grep, egrep, fgrep
done

if [ -f /etc/centminmod/custom_config.inc ]; then
  source /etc/centminmod/custom_config.inc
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

csf_switch_downloads() {
		mkdir -p /svr-setup
		rm -f /svr-setup/csf_final_update.sh
		wget -O /svr-setup/csf_final_update.sh https://download.centminmod.com/scripts/csf_final_update.sh
		chmod +x /svr-setup/csf_final_update.sh
		# update to Centmin Mod CSF edition and skip checksum/gpg checks for now
		# as csf.tgz isn't being repackaged with checksum/gpg optional checks
		/svr-setup/csf_final_update.sh --skip-security
		echo
}

ipv4get() {
	only=$1
	/usr/bin/curl -${ipv_forceopt}s ${CURL_TIMEOUTS} https://www.cloudflare.com/ips-v4/ > $CFIPLOG
	
	CFIPS=$(cat $CFIPLOG)
	
	if [[ "$only" != 'only' ]]; then
		echo "--------------------------------------------"
		echo " Downloading Cloudflare IP list"
		echo " from: https://www.cloudflare.com/ips-v4/"
		echo "--------------------------------------------"
		echo ""
		echo "--------------------------------------------"
		echo " Format for Centminmod.com Nginx Installer"
		echo "  1). add to nginx.conf"
		echo "  2). add to /etc/csf/csf.allow"
		echo "--------------------------------------------"
		
		for ip in $CFIPS; 
		do
			if [[ "$(ipcalc -c "$ip" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
				echo "set_real_ip_from $ip;" >> $CFIPNGINXLOG
				echo "csf -a $ip cloudflare" >> $CFIPCSFLOG
			fi
		done
		echo "real_ip_header X-Forwarded-For;" >> $CFIPNGINXLOG
		
		echo "--------------------------------------------"
		echo "  1). add to nginx.conf"
		echo "--------------------------------------------"
		cat $CFIPNGINXLOG
		
		echo ""
		
		echo "--------------------------------------------"
		echo "  2). add to /etc/csf/csf.allow"
		echo "--------------------------------------------"
		cat $CFIPCSFLOG
		
		rm -rf $CFIPLOG
		rm -rf $CFIPNGINXLOG
		rm -rf $CFIPCSFLOG
		
		echo "--------------------------------------------"
	elif [[ "$only" = 'only' ]]; then
		for ip in $CFIPS; 
		do
			if [[ "$(ipcalc -c "$ip" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
				echo "$ip"
			fi
		done
	fi
}

###############################
ipv6get() {
	only=$1

	/usr/bin/curl -${ipv_forceopt}s ${CURL_TIMEOUTS} https://www.cloudflare.com/ips-v6/ > $CFIP6LOG
	
	CFIPS=$(cat $CFIP6LOG)

	if [[ "$only" != 'only' ]]; then
		echo "--------------------------------------------"
		echo " Downloading Cloudflare IP list"
		echo " from: https://www.cloudflare.com/ips-v6/"
		echo "--------------------------------------------"
		echo ""
		echo "--------------------------------------------"
		echo " Format for Centminmod.com Nginx Installer"
		echo "  1). add to nginx.conf"
		echo "  2). add to /etc/csf/csf.allow"
		echo "--------------------------------------------"
		
		for ip in $CFIPS; 
		do
			if [[ "$(ipcalc -c "$ip" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
				echo "set_real_ip_from $ip;" >> $CFIPNGINXLOG
				echo "csf -a $ip cloudflare" >> $CFIPCSFLOG
			fi
		done
		echo "real_ip_header X-Forwarded-For;" >> $CFIPNGINXLOG
		
		echo "--------------------------------------------"
		echo "  1). add to nginx.conf"
		echo "--------------------------------------------"
		cat $CFIPNGINXLOG
		
		echo ""
		
		echo "--------------------------------------------"
		echo "  2). add to /etc/csf/csf.allow"
		echo "--------------------------------------------"
		cat $CFIPCSFLOG
		
		rm -rf $CFIPLOG
		rm -rf $CFIPNGINXLOG
		rm -rf $CFIPCSFLOG
		
		echo "--------------------------------------------"
	elif [[ "$only" = 'only' ]]; then
		for ip in $CFIPS; 
		do
			if [[ "$(ipcalc -c "$ip" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
				echo "$ip"
			fi
		done
	fi
}

###############################
csfadd() {
	/usr/bin/curl -${ipv_forceopt}s ${CURL_TIMEOUTS} https://www.cloudflare.com/ips-v4/ > $CFIPLOG
	/usr/bin/curl -${ipv_forceopt}s ${CURL_TIMEOUTS} https://www.cloudflare.com/ips-v6/ > $CFIP6LOG
	
	CFIPS=$(cat $CFIPLOG)
	CFIP6S=$(cat $CFIP6LOG)
	
	echo "--------------------------------------------"
	echo " Add Cloudflare IP list to CSF"
	echo " from: https://www.cloudflare.com/ips-v4/"
	echo " from: https://www.cloudflare.com/ips-v6/"
	echo "--------------------------------------------"
	echo ""


	echo "--------------------------------------------"
	echo "  Add to /etc/csf/csf.allow"
	echo "--------------------------------------------"

	for ip in $CFIPS; 
	do
		if [[ "$(grep "$ip" /etc/csf/csf.allow >/dev/null 2>&1; echo $?)" = '1' ]] || [[ "$(grep "$ip" /etc/csf/csf.ignore >/dev/null 2>&1; echo $?)" = '1' ]]; then
			if [[ "$(ipcalc -c "$ip" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
				csf -a "$ip" cloudflare
				echo "$ip" >> /etc/csf/csf.ignore
			fi
		fi
	done

	if [[ "$(awk -F '= ' '/^IPV6 =/ {print $2}' /etc/csf/csf.conf | sed -e 's|\"||g')" = '1' ]]; then
	for ip in $CFIP6S; 
	do
		if [[ "$(grep "$ip" /etc/csf/csf.allow >/dev/null 2>&1; echo $?)" = '1' ]] || [[ "$(grep "$ip" /etc/csf/csf.ignore >/dev/null 2>&1; echo $?)" = '1' ]]; then
			if [[ "$(ipcalc -c "$ip" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
				csf -a "$ip" cloudflare
				echo "$ip" >> /etc/csf/csf.ignore
			fi
		fi
	done
	fi

	# auto fix previous bug
	# https://community.centminmod.com/posts/45907/
	sed -i '/^ip/d' /etc/csf/csf.ignore

	# remove changed CF IPs from https://www.cloudflare.com/ips/
	sed -i '/^104.16.0.0\/12/d' /etc/csf/csf.ignore
	sed -i '/^199.27.128.0\/21/d' /etc/csf/csf.ignore
	sed -i '/^104.16.0.0\/12/d' /etc/csf/csf.allow
	sed -i '/^199.27.128.0\/21/d' /etc/csf/csf.allow
}

###############################
# a stopped nginx needs no reload: it reads cloudflare.conf when it starts,
# e.g. on a fresh install, where this runs before nginx is started. Only
# pgrep's "no match" (exit 1) means stopped: a pgrep error (2, 3, or 127
# when pgrep is missing) counts as running, so the reload is still tried
nginx_running() {
	pgrep -x nginx >/dev/null 2>&1
	[ $? -ne 1 ]
}

nginxsetup() {
	# Build the Cloudflare real IP include in a temp file and swap it in only
	# when both lists downloaded and validated, the content changed and
	# nginx -t passes. A failed, partial or non-list download keeps the
	# current include instead of truncating it. IPv6 ranges are always
	# trusted: Cloudflare connects over IPv6 whenever the origin has an AAAA
	# record, and trusting them is harmless on an IPv4-only server.
	# real_ip_header stays X-Forwarded-For: with real_ip_recursive off nginx
	# uses its last entry, which Cloudflare (and any proxy trusted in
	# cloudflare_customips.conf that appends to X-Forwarded-For) sets to the
	# address that connected to it. CF-Connecting-IP would be passed through
	# unchanged by such custom proxies, letting their clients pick their IP.
	local cfv4 cfv6 cidr tmpinc pretest count4=0 count6=0 rc=0
	local min4=10 min6=5
	local f2b
	f2b="$(CDPATH='' cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/fail2ban.sh"
	# set when nginx could not load a new cloudflare.conf, so an unchanged
	# run retries the reload; /run is emptied on reboot, when nginx starts fresh
	local ngxpend='/run/centminmod-cfips.nginx-reload-pending'
	local cfcustom='/usr/local/nginx/conf/cloudflare_customips.conf'
	echo
	cfv4=$(/usr/bin/curl -${ipv_forceopt}fsS ${CURL_TIMEOUTS} https://www.cloudflare.com/ips-v4/) || {
		echo "error: download of https://www.cloudflare.com/ips-v4/ failed, $CFINCLUDEFILE unchanged"
		return 1
	}
	cfv6=$(/usr/bin/curl -${ipv_forceopt}fsS ${CURL_TIMEOUTS} https://www.cloudflare.com/ips-v6/) || {
		echo "error: download of https://www.cloudflare.com/ips-v6/ failed, $CFINCLUDEFILE unchanged"
		return 1
	}
	cfv4=$(printf '%s\n' "$cfv4" | tr -d '\r')
	cfv6=$(printf '%s\n' "$cfv6" | tr -d '\r')
	# every entry must be a CIDR of the right family; reject the whole list
	# otherwise, and refuse absurdly wide prefixes such as 0.0.0.0/0 which
	# would let any client set its own address through CF-Connecting-IP
	for cidr in $cfv4; do
		if [[ "$cidr" =~ ^([0-9]{1,3}\.){3}[0-9]{1,3}/([0-9]{1,2})$ ]] && (( 10#${BASH_REMATCH[2]} >= 8 && 10#${BASH_REMATCH[2]} <= 32 )) && ipcalc -c "$cidr" >/dev/null 2>&1; then
			count4=$((count4+1))
		else
			echo "error: unexpected entry '${cidr:0:60}' in https://www.cloudflare.com/ips-v4/, $CFINCLUDEFILE unchanged"
			return 1
		fi
	done
	for cidr in $cfv6; do
		if [[ "$cidr" =~ ^[0-9A-Fa-f:]+/([0-9]{1,3})$ ]] && (( 10#${BASH_REMATCH[1]} >= 16 && 10#${BASH_REMATCH[1]} <= 128 )) && ipcalc -c "$cidr" >/dev/null 2>&1; then
			count6=$((count6+1))
		else
			echo "error: unexpected entry '${cidr:0:60}' in https://www.cloudflare.com/ips-v6/, $CFINCLUDEFILE unchanged"
			return 1
		fi
	done
	if (( count4 < min4 || count6 < min6 )); then
		echo "error: got $count4 IPv4 and $count6 IPv6 Cloudflare ranges, expected at least $min4 and $min6, $CFINCLUDEFILE unchanged"
		return 1
	fi
	if [ ! -f "$cfcustom" ]; then
		touch "$cfcustom"
		echo -e "# http://nginx.org/en/docs/http/ngx_http_realip_module.html#real_ip_recursive\nreal_ip_recursive off;" >> "$cfcustom"
	fi
	tmpinc=$(mktemp "${CFINCLUDEFILE%/*}/.cloudflare.conf.XXXXXX") || {
		echo "error: cannot create a temp file in ${CFINCLUDEFILE%/*}, $CFINCLUDEFILE unchanged"
		return 1
	}
	if ! {
		echo "# Cloudflare real IP ranges generated by tools/csfcf.sh nginx from"
		echo "# https://www.cloudflare.com/ips-v4/ and https://www.cloudflare.com/ips-v6/"
		echo "# This file is rewritten on each run, add your own trusted proxies to"
		echo "# $cfcustom instead"
		echo "include $cfcustom;"
		printf '%s\n' $cfv4 | LC_ALL=C sort -u | sed 's/.*/set_real_ip_from &;/'
		printf '%s\n' $cfv6 | LC_ALL=C sort -u | sed 's/.*/set_real_ip_from &;/'
		echo "real_ip_header X-Forwarded-For;"
	} > "$tmpinc" || ! chmod 0644 "$tmpinc"; then
		rm -f "$tmpinc"
		echo "error: could not write $tmpinc, $CFINCLUDEFILE unchanged"
		return 1
	fi
	# the group's status is its last echo's: check that every range made it
	if [ "$(grep -c '^set_real_ip_from ' "$tmpinc")" -ne "$(printf '%s\n' $cfv4 $cfv6 | LC_ALL=C sort -u | wc -l)" ]; then
		rm -f "$tmpinc"
		echo "error: the generated include is incomplete, $CFINCLUDEFILE unchanged"
		return 1
	fi
	if [ -f "$CFINCLUDEFILE" ] && cmp -s "$tmpinc" "$CFINCLUDEFILE"; then
		rm -f "$tmpinc"
		echo "$CFINCLUDEFILE is up to date ($count4 IPv4, $count6 IPv6 ranges)"
		# finish an nginx reload that failed after an earlier update
		if [ -e "$ngxpend" ]; then
			if ! nginx -t >/dev/null 2>&1; then
				echo "error: nginx -t still fails (run nginx -t): nginx is not using $CFINCLUDEFILE yet"
				rc=1
			elif ! nginx_running; then
				rm -f "$ngxpend"
				echo "nginx is not running, so no reload is needed"
			elif service nginx reload >/dev/null 2>&1; then
				rm -f "$ngxpend"
				echo "reloaded nginx, which an earlier update could not do"
			else
				echo "error: the nginx reload still fails: nginx is not using $CFINCLUDEFILE yet"
				rc=1
			fi
		fi
		# also retries a fail2ban ignore-list rebuild that failed after an
		# earlier update; a no-op when that list is current
		if [ -f "$f2b" ] && ! bash "$f2b" ensure cmupdate >/dev/null 2>&1; then
			echo "warning: tools/fail2ban.sh ensure failed, see /var/log/centminmod-fail2ban.log"
			rc=1
		fi
		return $rc
	fi
	# test the config before the swap too: an error that is already there
	# is not caused by the new ranges and must not block their refresh
	if nginx -t >/dev/null 2>&1; then pretest=ok; else pretest=failed; fi
	rm -f "${CFINCLUDEFILE}.prev"
	if [ -f "$CFINCLUDEFILE" ] && ! \cp -af "$CFINCLUDEFILE" "${CFINCLUDEFILE}.prev"; then
		rm -f "$tmpinc" "${CFINCLUDEFILE}.prev"
		echo "error: could not back up $CFINCLUDEFILE, left unchanged"
		return 1
	fi
	if ! mv -f "$tmpinc" "$CFINCLUDEFILE"; then
		rm -f "$tmpinc"
		echo "error: could not replace $CFINCLUDEFILE, left unchanged"
		return 1
	fi
	if [[ "$pretest" = ok ]]; then
		if ! nginx -t >/dev/null 2>&1; then
			if [ -f "${CFINCLUDEFILE}.prev" ]; then
				\cp -af "${CFINCLUDEFILE}.prev" "$CFINCLUDEFILE"
				echo "error: nginx -t failed with the new $CFINCLUDEFILE, previous version restored (run nginx -t for details)"
			else
				rm -f "$CFINCLUDEFILE"
				echo "error: nginx -t failed with the new $CFINCLUDEFILE, removed it again (run nginx -t for details)"
			fi
			return 1
		fi
		if ! nginx_running; then
			rm -f "$ngxpend"
			echo "updated $CFINCLUDEFILE ($count4 IPv4, $count6 IPv6 ranges), nginx is not running, so no reload is needed"
		elif ! service nginx reload >/dev/null 2>&1; then
			: > "$ngxpend" 2>/dev/null
			echo "error: updated $CFINCLUDEFILE ($count4 IPv4, $count6 IPv6 ranges), but the nginx reload failed: the next run tries again"
			rc=1
		elif [ -f "${CFINCLUDEFILE}.prev" ]; then
			rm -f "$ngxpend"
			echo "updated $CFINCLUDEFILE ($count4 IPv4, $count6 IPv6 ranges), previous version kept in ${CFINCLUDEFILE}.prev"
		else
			rm -f "$ngxpend"
			echo "created $CFINCLUDEFILE ($count4 IPv4, $count6 IPv6 ranges)"
		fi
	elif nginx -t >/dev/null 2>&1; then
		# the earlier error was the missing or old file itself
		if ! nginx_running; then
			rm -f "$ngxpend"
			echo "updated $CFINCLUDEFILE ($count4 IPv4, $count6 IPv6 ranges), nginx -t passes again, nginx is not running, so no reload is needed"
		elif service nginx reload >/dev/null 2>&1; then
			rm -f "$ngxpend"
			echo "updated $CFINCLUDEFILE ($count4 IPv4, $count6 IPv6 ranges), nginx -t passes again and nginx was reloaded"
		else
			: > "$ngxpend" 2>/dev/null
			echo "error: updated $CFINCLUDEFILE ($count4 IPv4, $count6 IPv6 ranges), nginx -t passes again but the nginx reload failed: the next run tries again"
			rc=1
		fi
	else
		: > "$ngxpend" 2>/dev/null
		echo "updated $CFINCLUDEFILE ($count4 IPv4, $count6 IPv6 ranges)"
		echo "error: nginx -t already failed before this update, so nginx was not reloaded. Fix the error nginx -t shows; the next run reloads nginx"
		rc=1
	fi
	# fail2ban's ignore list holds these ranges: rebuild it now rather than at
	# the next cmupdate. It does nothing unless FAIL2BAN_INSTALL='y'
	if [ -f "$f2b" ] && ! bash "$f2b" ensure cmupdate >/dev/null 2>&1; then
		echo "warning: tools/fail2ban.sh ensure failed, see /var/log/centminmod-fail2ban.log"
		rc=1
	fi
	return $rc
}

###############################
apachesetup() {
	# mod_remoteip
	# https://support.cloudflare.com/hc/en-us/articles/360029696071
	if [ -d /etc/httpd/conf/extra ]; then
		echo
		# echo "create $CFINCLUDEFILE_APACHE include file"
		if [ -f "$CFINCLUDEFILE_APACHE" ]; then
			\cp -af "$CFINCLUDEFILE_APACHE" "${CFINCLUDEFILE_APACHE}.bak"
		fi
		echo > $CFINCLUDEFILE_APACHE
		cflista=$(/usr/bin/curl -${ipv_forceopt}s ${CURL_TIMEOUTS} https://www.cloudflare.com/ips-v4/)
		cflistb=$(/usr/bin/curl -${ipv_forceopt}s ${CURL_TIMEOUTS} https://www.cloudflare.com/ips-v6/)
		if [ ! -f /etc/httpd/conf/extra/cloudflare_customips.conf ]; then
			touch /etc/httpd/conf/extra/cloudflare_customips.conf
		fi
		echo "Include /etc/httpd/conf/extra/cloudflare_customips.conf" >> $CFINCLUDEFILE_APACHE
		for i in $cflista; do
      	if [[ "$(ipcalc -c "$i" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        		echo "RemoteIPTrustedProxy $i" >> $CFINCLUDEFILE_APACHE
      	fi
		done
		if [[ -f /etc/sysconfig/network && "$(awk -F "=" '/NETWORKING_IPV6/ {print $2}' /etc/sysconfig/network | grep 'yes' >/dev/null 2>&1; echo $?)" = '0' ]]; then
			for i in $cflistb; do
      	if [[ "$(ipcalc -c "$i" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        			echo "RemoteIPTrustedProxy $i" >> $CFINCLUDEFILE_APACHE
      	fi
			done
		else
			for i in $cflistb; do
      	if [[ "$(ipcalc -c "$i" >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        			echo "#RemoteIPTrustedProxy $i" >> $CFINCLUDEFILE_APACHE
      	fi
			done
		fi
		echo "RemoteIPHeader CF-Connecting-IP" >> $CFINCLUDEFILE_APACHE
		# echo 'LogFormat "%{CF-Connecting-IP}i %l %u %t "%r" %>s %O "%{Referer}i" "%{User-Agent}i"" cfproxy'  >> $CFINCLUDEFILE_APACHE
		if [[ "$(diff -u "${CFINCLUDEFILE_APACHE}.bak" "$CFINCLUDEFILE_APACHE" >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
			service httpd reload >/dev/null 2>&1
		fi
		rm -rf "${CFINCLUDEFILE_APACHE}.bak"
		echo "created $CFINCLUDEFILE_APACHE include file"
	fi
}

haproxy_ips() {
  if [[ -f /usr/local/src/centminmod/tools/csfcf.sh && -d /etc/haproxy/ ]]; then
  	echo "populate cloudflare IPs in /etc/haproxy/cfips"
    echo -n > /etc/haproxy/cfips
    /usr/local/src/centminmod/tools/csfcf.sh ipv4-only >> /etc/haproxy/cfips
    /usr/local/src/centminmod/tools/csfcf.sh ipv6-only >> /etc/haproxy/cfips
    cat /etc/haproxy/cfips
  fi
}

###############################
case "$1" in
ipv4)
	ipv4get
;;
ipv6)
	ipv6get
;;
ipv4-only)
	ipv4get only
;;
ipv6-only)
	ipv6get only
;;
csf)
	csfadd
;;
nginx)
	nginxsetup
;;
apache)
	apachesetup
;;
haproxy)
	haproxy_ips
;;
auto)
	csf_switch_downloads
	csfadd
	nginxsetup
	haproxy_ips
;;
auto-apache)
	csfadd
	apachesetup
;;
*)
echo "$0 {ipv4|ipv6|ipv4-only|ipv6-only|csf|nginx|apache|haproxy|auto}"
;;
esac
exit