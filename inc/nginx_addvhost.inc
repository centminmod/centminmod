. "${SCRIPT_DIR}/inc/site_install.inc"

nginx_auditd_sync() {
  # if tools/auditd.sh is setup for auditd services
  # then ensure everytime a new nginx vhost is added
  # that auditd rules configuration is updated to
  # add that new nginx vhost for auditd rule tracking
  if [[ "$(systemctl is-enabled auditd)" = 'enabled' && -f "${SCRIPT_DIR}/tools/auditd.sh" ]]; then
    "${SCRIPT_DIR}/tools/auditd.sh" updaterules
  fi
}

check_dns() {
  vhostname_dns="$1"
    # if CHECKIDN = 0 then internationalized domain name which not supported by letsencrypt
    CHECKIDN=$(echo $vhostname_dns | idn | grep '^xn--' >/dev/null 2>&1; echo $?)
    if [[ "$CHECKIDN" = '0' ]]; then
      TOPLEVELCHECK=$(dig soa @8.8.8.8 $vhostname_dns | grep -v ^\; | grep SOA | awk '{print $1}' | sed 's/\.$//' | idn)
    else
      TOPLEVELCHECK=$(dig soa @8.8.8.8 $vhostname_dns | grep -v ^\; | grep SOA | awk '{print $1}' | sed 's/\.$//')
    fi
    if [[ "$TOPLEVELCHECK" = "$vhostname_dns" ]]; then
      # top level domain
      TOPLEVEL=y
    elif [[ -z "$TOPLEVELCHECK" ]]; then
      # vhost dns not setup
      TOPLEVEL=z
      # if [[ "$(echo $vhostname_dns | grep -o "\." | wc -l)" -le '1' ]]; then
      #   TOPLEVEL=y
      # else
      #   TOPLEVEL=n
      # fi
    else
      # subdomain or non top level domain
      TOPLEVEL=n
    fi
    echo
    if [[ "$TOPLEVEL" = [yY] ]]; then
      VHOST_ACHECK=$(dig -t A +short @8.8.8.8 $vhostname_dns)
      VHOST_ACHECKLIST=$(echo $VHOST_ACHECK | xargs)
      VHOST_AAAACHECK=$(dig -t AAAA +short @8.8.8.8 $vhostname_dns)
      VHOST_AAAACHECKLIST=$(echo $VHOST_AAAACHECK | xargs)
      VHOST_AWWWCHECK=$(dig -t A +short @8.8.8.8 www.$vhostname_dns | grep -v $vhostname_dns)
      VHOST_AWWWCHECKLIST=$(echo $VHOST_AWWWCHECK | xargs)
      VHOST_AAAAWWWCHECK=$(dig -t AAAA +short @8.8.8.8 www.$vhostname_dns | grep -v $vhostname_dns)
      VHOST_AAAAWWWCHECKLIST=$(echo $VHOST_AAAAWWWCHECK | xargs)
      ISCF_ACHECK=$(dig -t A +short @8.8.8.8 $vhostname_dns | while read i; do curl -${ipv_forceopt}s${CURL_TIMEOUTS} https://ipinfo.io/$i/org; done | uniq | grep -E -io 'Cloudflare|Incapsula|Sucuri')
      ISCF_AWWWCHECK=$(dig -t A +short @8.8.8.8 www.$vhostname_dns | while read i; do curl -${ipv_forceopt}s${CURL_TIMEOUTS} https://ipinfo.io/$i/org; done | uniq | grep -E -io 'Cloudflare|Incapsula|Sucuri')
      declare -a dnsa=($VHOST_ACHECK)
      dnsa_noips=${#dnsa[@]}
      declare -a dnsawww=($VHOST_AWWWCHECK)
      dnsawww_noips=${#dnsawww[@]}

      ISCF_AAAACHECK=$(dig -t AAAA +short @8.8.8.8 $vhostname_dns | while read i; do curl -${ipv_forceopt}s${CURL_TIMEOUTS} https://ipinfo.io/$i/org; done | uniq | grep -E -io 'Cloudflare|Incapsula|Sucuri')
      ISCF_AAAAWWWCHECK=$(dig -t AAAA +short @8.8.8.8 www.$vhostname_dns | while read i; do curl -${ipv_forceopt}s${CURL_TIMEOUTS} https://ipinfo.io/$i/org; done | uniq | grep -E -io 'Cloudflare|Incapsula|Sucuri')
      declare -a dnsaaaa=($VHOST_AAAACHECK)
      dnsaaaa_noips=${#dnsaaaa[@]}
      declare -a dnsaaaawww=($VHOST_AAAAWWWCHECK)
      dnsaaaawww_noips=${#dnsaaaawww[@]}
      pingcheck_ipfour=$(ping -c1 $vhostname_dns  >/dev/null 2>&1; echo $?)
      pingcheck_ipsix=$(ping6 -c1 $vhostname_dns  >/dev/null 2>&1; echo $?)
      pingcheck_ipfour_www=$(ping -c1 www.$vhostname_dns  >/dev/null 2>&1; echo $?)
      pingcheck_ipsix_www=$(ping6 -c1 www.$vhostname_dns  >/dev/null 2>&1; echo $?)
    else
      VHOST_ACHECK=$(dig -t A +short @8.8.8.8 $vhostname_dns)
      VHOST_ACHECKLIST=$(echo $VHOST_ACHECK | xargs)
      VHOST_AAAACHECK=$(dig -t AAAA +short @8.8.8.8 $vhostname_dns)
      VHOST_AAAACHECKLIST=$(echo $VHOST_AAAACHECK | xargs)
      ISCF_ACHECK=$(dig -t A +short @8.8.8.8 $vhostname_dns | while read i; do curl -${ipv_forceopt}s${CURL_TIMEOUTS} https://ipinfo.io/$i/org; done | uniq | grep -E -io 'Cloudflare|Incapsula|Sucuri')
      declare -a dnsa=($VHOST_ACHECK)
      dnsa_noips=${#dnsa[@]}

      ISCF_AAAACHECK=$(dig -t AAAA +short @8.8.8.8 $vhostname_dns | while read i; do curl -${ipv_forceopt}s${CURL_TIMEOUTS} https://ipinfo.io/$i/org; done | uniq | grep -E -io 'Cloudflare|Incapsula|Sucuri')
      declare -a dnsaaaa=($VHOST_AAAACHECK)
      dnsaaaa_noips=${#dnsaaaa[@]}

      pingcheck_ipfour=$(ping -c1 $vhostname_dns  >/dev/null 2>&1; echo $?)
      pingcheck_ipsix=$(ping6 -c1 $vhostname_dns  >/dev/null 2>&1; echo $?)
    fi
    echo
    if [[ "$TOPLEVEL" = [yY] ]]; then
      cecho "$vhostname_dns is a top level domain" $boldyellow  
      if [ "$VHOST_ACHECK" ]; then
        cecho "your server IPv4 IP address: $CNIP" $boldyellow
        if [[ "$ISCF_ACHECK" = 'Cloudflare' || "$ISCF_ACHECK" = 'cloudflare' ]]; then
          echo
          cecho "$vhostname_dns IPv4 DNS A record is behind Cloudflare IPs" $boldyellow
        elif [[ "$ISCF_ACHECK" = 'Incapsula' || "$ISCF_ACHECK" = 'Incapsula' ]]; then
          echo
          cecho "$vhostname_dns IPv4 DNS A record is behind Incapsula IPs" $boldyellow
        elif [[ "$ISCF_ACHECK" = 'Sucuri' || "$ISCF_ACHECK" = 'Sucuri' ]]; then
          echo
          cecho "$vhostname_dns IPv4 DNS A record is behind Sucuri IPs" $boldyellow
        fi
        cecho "current DNS A record IPv4 address for $vhostname_dns is: $VHOST_ACHECKLIST" $boldyellow
        if [ "$SECOND_IP" ]; then
          LOCAL_VHOST_ACHECK=$(ip a | grep 'inet' | grep $VHOST_ACHECK >/dev/null 2>&1; echo $?)
        else
          LOCAL_VHOST_ACHECK=$(ifconfig | grep 'inet' | grep $VHOST_ACHECK >/dev/null 2>&1; echo $?)
        fi
        if [[ -z "$ISCF_ACHECK" && "$LOCAL_VHOST_ACHECK" != '0' ]]; then
          echo
          cecho "!! Error: DNS A record IP doesn't match any found on this server" $boldyellow
          cecho "Cloudflare users: public Cloudflare IP won't match server IP, so ignore this & continue" $boldyellow
          echo
          read -ep "Abort this Nginx vhost domain setup to setup updated DNS A record(s) first? [y/n]: " letabort
          if [[ "$letabort" = [yY] ]]; then
            exit
          fi
        fi
      else
        cecho "your server IPv4 IP address: $CNIP" $boldyellow
        cecho "current DNS A record IPv4 address for $vhostname_dns is: $VHOST_ACHECKLIST" $boldyellow
        cecho "!! Error: missing DNS A record for $vhostname_dns" $boldyellow
        echo
        read -ep "Abort this Nginx vhost domain setup to setup proper DNS A record(s) first? [y/n]: " letabort
        if [[ "$letabort" = [yY] ]]; then
          exit
        fi
      fi
      if [ "$VHOST_AAAACHECK" ]; then
        # cecho "your server IPv6 IP address: $CNIP" $boldyellow
        if [[ "$ISCF_AAAACHECK" = 'Cloudflare' || "$ISCF_AAAACHECK" = 'cloudflare' ]]; then
          echo
          cecho "$vhostname_dns IPv6 DNS AAAA record is behind Cloudflare IPs" $boldyellow
          if [[ "$pingcheck_ipsix" -ne '0' ]]; then
            cecho "your server doesn't have IPv6 connectivity, so ensure on your" $boldyellow
            cecho "Cloudflare account > Network tab you enable Pseudo IPv4" $boldyellow
            cecho "https://community.centminmod.com/threads/17066/" $boldyellow
          fi
        elif [[ "$ISCF_AAAACHECK" = 'Incapsula' || "$ISCF_AAAACHECK" = 'Incapsula' ]]; then
          echo
          cecho "$vhostname_dns IPv6 DNS AAAA record is behind Incapsula IPs" $boldyellow
        elif [[ "$ISCF_AAAACHECK" = 'Sucuri' || "$ISCF_AAAACHECK" = 'Sucuri' ]]; then
          echo
          cecho "$vhostname_dns IPv6 DNS AAAA record is behind Sucuri IPs" $boldyellow
        fi
        cecho "current DNS AAAA record IPv6 address for $vhostname_dns is: $VHOST_AAAACHECKLIST" $boldyellow
        # if [[ -z "$ISCF_AAAACHECK" && "$(ifconfig | grep 'inet' | grep $VHOST_AAAACHECK >/dev/null 2>&1; echo $?)" != '0' ]]; then
        #   echo
        #   cecho "!! Error: DNS AAAA record IP doesn't match any found on this server" $boldyellow
        #   cecho "You can ignore this error if you did not setup a DNS AAAA IPv6 record for $vhostname_dns" $boldyellow
        #   cecho "and did not configure Nginx vhost for IPv6. So you can answer no = n to Abort prompt below" $boldyellow
        #   echo
        #   read -ep "Abort this Nginx vhost domain setup to setup updated DNS A record(s) first? [y/n]: " letabort
        #   if [[ "$letabort" = [yY] ]]; then
        #     exit
        #   fi
        # fi
      # else
      #   # cecho "your server IPv6 address: $CNIP" $boldyellow
      #   cecho "current DNS AAAA record IPv6 address for $vhostname_dns is: $VHOST_AAAACHECKLIST" $boldyellow
      #   cecho "!! Error: missing DNS AAAA record for $vhostname_dns" $boldyellow
      #   echo
      #   read -ep "Abort this Nginx vhost domain setup to setup proper DNS A record(s) first? [y/n]: " letabort
      #   if [[ "$letabort" = [yY] ]]; then
      #     exit
      #   fi
      fi
      if [ "$VHOST_AWWWCHECK" ]; then
        if [[ "$ISCF_AWWWCHECK" = 'Cloudflare' || "$ISCF_AWWWCHECK" = 'cloudflare' ]]; then
          echo
          cecho "www.$vhostname_dns IPv4 DNS A record is behind Cloudflare IPs" $boldyellow
        elif [[ "$ISCF_AWWWCHECK" = 'Incapsula' || "$ISCF_AWWWCHECK" = 'Incapsula' ]]; then
          echo
          cecho "www.$vhostname_dns IPv4 DNS A record is behind Incapsula IPs" $boldyellow
        elif [[ "$ISCF_AWWWCHECK" = 'Sucuri' || "$ISCF_AWWWCHECK" = 'Sucuri' ]]; then
          echo
          cecho "www.$vhostname_dns IPv4 DNS A record is behind Sucuri IPs" $boldyellow
        fi
        cecho "current DNS A record IP address for www.$vhostname_dns is: $VHOST_AWWWCHECKLIST" $boldyellow
        if [ "$SECOND_IP" ]; then
          LOCAL_VHOST_AWWWCHECK=$(ip a | grep 'inet' | grep $VHOST_AWWWCHECK >/dev/null 2>&1; echo $?)
        else
          LOCAL_VHOST_AWWWCHECK=$(ifconfig | grep 'inet' | grep $VHOST_AWWWCHECK >/dev/null 2>&1; echo $?)
        fi
        if [[ -z "$ISCF_AWWWCHECK" && "$LOCAL_VHOST_AWWWCHECK" != '0' ]]; then
          echo
          cecho "!! Error: DNS A record IP doesn't match any found on this server" $boldyellow
          cecho "Cloudflare users: public Cloudflare IP won't match server IP, so ignore this & continue" $boldyellow
          echo
          read -ep "Abort this Nginx vhost domain setup to setup updated DNS A record(s) first? [y/n]: " letabort
          if [[ "$letabort" = [yY] ]]; then
            exit
          fi
        fi
      else
        cecho "current DNS A record IP address for www.$vhostname_dns is: $VHOST_AWWWCHECKLIST" $boldyellow
        cecho "!! Error: missing DNS A record for www.$vhostname_dns" $boldyellow
        echo
        read -ep "Abort this Nginx vhost domain setup to setup proper DNS A record(s) first? [y/n]: " letabort
        if [[ "$letabort" = [yY] ]]; then
          exit
        fi
      fi
      if [ "$VHOST_AAAAWWWCHECK" ]; then
        if [[ "$ISCF_AAAAWWWCHECK" = 'Cloudflare' || "$ISCF_AAAAWWWCHECK" = 'cloudflare' ]]; then
          echo
          cecho "www.$vhostname_dns IPv6 DNS AAAA record is behind Cloudflare IPs" $boldyellow
          if [[ "$pingcheck_ipsix_www" -ne '0' ]]; then
            cecho "your server doesn't have IPv6 connectivity, so ensure on your" $boldyellow
            cecho "Cloudflare account > Network tab you enable Pseudo IPv4" $boldyellow
            cecho "https://community.centminmod.com/threads/17066/" $boldyellow
          fi
        elif [[ "$ISCF_AAAAWWWCHECK" = 'Incapsula' || "$ISCF_AAAAWWWCHECK" = 'Incapsula' ]]; then
          echo
          cecho "www.$vhostname_dns IPv6 DNS A record is behind Incapsula IPs" $boldyellow
        elif [[ "$ISCF_AAAAWWWCHECK" = 'Sucuri' || "$ISCF_AAAAWWWCHECK" = 'Sucuri' ]]; then
          echo
          cecho "www.$vhostname_dns IPv6 DNS A record is behind Sucuri IPs" $boldyellow
        fi
        cecho "current DNS AAAA record IPv6 address for www.$vhostname_dns is: $VHOST_AAAAWWWCHECKLIST" $boldyellow
        # if [[ -z "$ISCF_AAAAWWWCHECK" && "$(ifconfig | grep 'inet' | grep $VHOST_AAAAWWWCHECK >/dev/null 2>&1; echo $?)" != '0' ]]; then
        #   echo
        #   cecho "!! Error: DNS AAAA record IP doesn't match any found on this server" $boldyellow
        #   cecho "You can ignore this error if you did not setup a DNS AAAA IPv6 record for www.$vhostname_dns" $boldyellow
        #   cecho "and did not configure Nginx vhost for IPv6. So you can answer no = n to Abort prompt below" $boldyellow
        #   echo
        #   read -ep "Abort this Nginx vhost domain setup to setup updated DNS A record(s) first? [y/n]: " letabort
        #   if [[ "$letabort" = [yY] ]]; then
        #     exit
        #   fi
        # fi
      # else
      #   cecho "current DNS AAAA record IPv6 address for www.$vhostname_dns is: $VHOST_AAAAWWWCHECKLIST" $boldyellow
      #   cecho "!! Error: missing DNS AAAA record for www.$vhostname_dns" $boldyellow
      #   cecho "You can ignore this error if you did not setup a DNS AAAA IPv6 record for www.$vhostname_dns" $boldyellow
      #   cecho "and did not configure Nginx vhost for IPv6. So you can answer no = n to Abort prompt below" $boldyellow
      #   echo
      #   read -ep "Abort this Nginx vhost domain setup to setup proper DNS AAAA record(s) first? [y/n]: " letabort
      #   if [[ "$letabort" = [yY] ]]; then
      #     exit
      #   fi
      fi
    elif [[ "$TOPLEVEL" = 'z' ]]; then
      cecho "!! Error: $vhostname_dns DNS records not found or setup properly yet or $vhostname_dns invalid" $boldyellow
      echo
      read -ep "Abort this Nginx vhost domain setup to setup proper DNS A record(s) first? [y/n]: " letabort
      if [[ "$letabort" = [yY] ]]; then
        exit
      fi
    else
      cecho "$vhostname_dns is not a top level domain" $boldyellow
      if [ "$VHOST_ACHECK" ]; then
        cecho "your server IPv4 IP address: $CNIP" $boldyellow
        if [[ "$ISCF_ACHECK" = 'Cloudflare' || "$ISCF_ACHECK" = 'cloudflare' ]]; then
          echo
          cecho "$vhostname_dns IPv4 DNS A record is behind Cloudflare IPs" $boldyellow
        elif [[ "$ISCF_ACHECK" = 'Incapsula' || "$ISCF_ACHECK" = 'Incapsula' ]]; then
          echo
          cecho "$vhostname_dns IPv4 DNS A record is behind Incapsula IPs" $boldyellow
        elif [[ "$ISCF_ACHECK" = 'Sucuri' || "$ISCF_ACHECK" = 'Sucuri' ]]; then
          echo
          cecho "$vhostname_dns IPv4 DNS A record is behind Sucuri IPs" $boldyellow
        fi
        cecho "current DNS A record IPv4 address for $vhostname_dns is: $VHOST_ACHECKLIST" $boldyellow
        if [ "$SECOND_IP" ]; then
          LOCAL_VHOST_ACHECK=$(ip a | grep 'inet' | grep $VHOST_ACHECK >/dev/null 2>&1; echo $?)
        else
          LOCAL_VHOST_ACHECK=$(ifconfig | grep 'inet' | grep $VHOST_ACHECK >/dev/null 2>&1; echo $?)
        fi
        if [[ -z "$ISCF_ACHECK" && "$LOCAL_VHOST_ACHECK" != '0' ]]; then
          echo
          cecho "!! Error: DNS A record IP doesn't match any found on this server" $boldyellow
          cecho "Cloudflare users: public Cloudflare IP won't match server IP, so ignore this & continue" $boldyellow
          echo
          read -ep "Abort this Nginx vhost domain setup to setup updated DNS A record(s) first? [y/n]: " letabort
          if [[ "$letabort" = [yY] ]]; then
            exit
          fi
        fi
      else
        cecho "current DNS A record IPv4 address for $vhostname_dns is: $VHOST_ACHECKLIST" $boldyellow
        cecho "!! Error: missing DNS A record for $vhostname_dns" $boldyellow
        echo
        read -ep "Abort this Nginx vhost domain setup to setup proper DNS A record(s) first? [y/n]: " letabort
        if [[ "$letabort" = [yY] ]]; then
          exit
        fi
      fi
      if [ "$VHOST_AAAACHECK" ]; then
        # cecho "your server IPv6 IP address: $CNIP" $boldyellow
        if [[ "$ISCF_AAAACHECK" = 'Cloudflare' || "$ISCF_AAAACHECK" = 'cloudflare' ]]; then
          echo
          cecho "$vhostname_dns IPv6 DNS AAAA record is behind Cloudflare IPs" $boldyellow
          if [[ "$pingcheck_ipsix" -ne '0' ]]; then
            cecho "your server doesn't have IPv6 connectivity, so ensure on your" $boldyellow
            cecho "Cloudflare account > Network tab you enable Pseudo IPv4" $boldyellow
            cecho "https://community.centminmod.com/threads/17066/" $boldyellow
          fi
        elif [[ "$ISCF_AAAACHECK" = 'Incapsula' || "$ISCF_AAAACHECK" = 'Incapsula' ]]; then
          echo
          cecho "$vhostname_dns IPv6 DNS A record is behind Incapsula IPs" $boldyellow
        elif [[ "$ISCF_AAAACHECK" = 'Sucuri' || "$ISCF_AAAACHECK" = 'Sucuri' ]]; then
          echo
          cecho "$vhostname_dns IPv6 DNS A record is behind Sucuri IPs" $boldyellow
        fi
        cecho "current DNS AAAA record IPv6 address for $vhostname_dns is: $VHOST_AAAACHECKLIST" $boldyellow
        # if [[ -z "$ISCF_AAAACHECK" && "$(ifconfig | grep 'inet' | grep $VHOST_AAAACHECK >/dev/null 2>&1; echo $?)" != '0' ]]; then
        #   echo
        #   cecho "!! Error: DNS AAAA record IP doesn't match any found on this server" $boldyellow
        #   cecho "You can ignore this error if you did not setup a DNS AAAA IPv6 record for $vhostname_dns" $boldyellow
        #   cecho "and did not configure Nginx vhost for IPv6. So you can answer no = n to Abort prompt below" $boldyellow
        #   echo
        #   read -ep "Abort this Nginx vhost domain setup to setup updated DNS A record(s) first? [y/n]: " letabort
        #   if [[ "$letabort" = [yY] ]]; then
        #     exit
        #   fi
        # fi
      # else
      #   # cecho "your server IPv6 IP address: $CNIP" $boldyellow
      #   cecho "current DNS AAAA record IPv6 address for $vhostname_dns is: $VHOST_AAAACHECKLIST" $boldyellow
      #   cecho "!! Error: missing DNS AAAA record for $vhostname_dns" $boldyellow
      #   cecho "You can ignore this error if you did not setup a DNS AAAA IPv6 record for $vhostname_dns" $boldyellow
      #   cecho "and did not configure Nginx vhost for IPv6. So you can answer no = n to Abort prompt below" $boldyellow
      #   echo
      #   read -ep "Abort this Nginx vhost domain setup to setup proper DNS AAAA record(s) first? [y/n]: " letabort
      #   if [[ "$letabort" = [yY] ]]; then
      #     exit
      #   fi
      fi
    fi
    echo
    read -ep "Do you want to continue [y/n]: " let_continue
    if [[ "$let_continue" != [yY] ]]; then
      exit
    fi
}

lemsgdns() {
  echo
  cecho "---------------------------------------------------------------" $boldyellow
  cecho "To get Letsencrypt SSL certificate, you must already have updated intended" $boldgreen
  cecho "domain vhost name's DNS A record to this server's IP addresss." $boldgreen
  cecho "If top level domain, DNS A record is needed also for www. version of domain" $boldgreen
  cecho "otherwise, Letsencrypt domain name validation will fail." $boldgreen
  cecho "---------------------------------------------------------------" $boldyellow
  read -ep "continue [y/n] ? " _lemsgdnsproceed
  if [[ "$_lemsgdnsproceed" != [yY] ]]; then
    echo
    echo "aborting..."
    echo
    exit
  fi
}

info_notice() {
cecho "---------------------------------------------------------------" $boldyellow
cecho "Important Information" $boldgreen
cecho "---------------------------------------------------------------" $boldyellow
echo
echo "You are about to create an Nginx vhost site account with/without"
echo "HTTPS/SSL support. Details of this process are outlined on site"
echo "at centminmod.com/nginx_domain_dns_setup.html. Also read the"
echo "continually updated Getting Started Guide for Centmin Mod usage"
echo "at centminmod.com/getstarted.html which covers the pure-ftpd"
echo "ftp username that is auto generated with the Nginx vhost site."
cecho "---------------------------------------------------------------" $boldyellow
echo "403 Permission denied message handling"
echo "if after vhost site setup you encounter 403 permission denied errors,"
echo "check https://community.centminmod.com/threads/7308/ to see if your"
echo "site needs tools/autoprotect.sh tweaking/whitelisting"
cecho "---------------------------------------------------------------" $boldyellow
if [[ "$LETSENCRYPT_DETECT" != [yY] ]]; then
echo "[ LETSENCRYPT_DETECT is not enabled ]"
echo "Ignore this message if you do not want HTTPS based web site otherwise"
echo "read below carefully."
echo
echo "Free letsencrypt SSL certificates integration if"
echo "you want to obtain free letsencrypt SSL certificate for HTTPS site,"
echo "you will need to manually enable LETSENCRYPT_DETECT='y' outlined"
echo "at https://centminmod.com/letsencrypt-freessl.html so exit this "
echo "routine first and set LETSENCRYPT_DETECT='y' and update domain "
echo "DNS A record first, then re-run vhost site creation menu option"
echo
echo "Cloudflare users: if intended domain is behind Cloudflare,"
echo
echo "It's highly recommended to enable Cloudflare DNS API for Letsencrypt"
echo "domain verification for more troublefree verifications"
echo "Instructions at https://centminmod.com/letsencrypt-freessl.html#dns"
cecho "---------------------------------------------------------------" $boldyellow
fi
echo
read -ep "Do you want to continue with Nginx vhost site creation ? [y/n] " dovhost_continue
echo

if [[ "$dovhost_continue" != [yY] ]]; then
  echo "aborting Nginx vhost setup..."
  exit
fi
}

sslvhost() {

cecho "---------------------------------------------------------------" $boldyellow
cecho "SSL Vhost Setup..." $boldgreen
cecho "---------------------------------------------------------------" $boldyellow
echo ""

if [ ! -f /usr/local/nginx/conf/ssl ]; then
  mkdir -p /usr/local/nginx/conf/ssl
fi

if [ ! -d /usr/local/nginx/conf/ssl/${vhostname} ]; then
  mkdir -p /usr/local/nginx/conf/ssl/${vhostname}
fi

# cloudflare authenticated origin pull cert
# setup https://community.centminmod.com/threads/13847/
if [ ! -d /usr/local/nginx/conf/ssl/cloudflare/${vhostname} ]; then
  mkdir -p /usr/local/nginx/conf/ssl/cloudflare/${vhostname}
  /usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh fetch "$CLOUDFLARE_AUTHORIGINPULLCERT" /usr/local/nginx/conf/ssl/cloudflare/${vhostname}/origin.crt -4
elif [ -d /usr/local/nginx/conf/ssl/cloudflare/${vhostname} ]; then
  /usr/local/src/centminmod/tools/cf-authenticated-origin-cert-update.sh fetch "$CLOUDFLARE_AUTHORIGINPULLCERT" /usr/local/nginx/conf/ssl/cloudflare/${vhostname}/origin.crt -4
fi

if [ ! -f /usr/local/nginx/conf/ssl_include.conf ]; then
cat > "/usr/local/nginx/conf/ssl_include.conf"<<EVS
ssl_session_cache      shared:SSL:10m;
ssl_session_timeout    60m;
ssl_protocols  TLSv1 TLSv1.1 TLSv1.2;
EVS
fi

cd /usr/local/nginx/conf/ssl/${vhostname}
# not a fixed name in /tmp: two runs at the same time would mix their certificates
ssl_tmp=$(mktemp -d "${TMPDIR:-/tmp}/sslvhost.XXXXXX") || return 1

cecho "---------------------------------------------------------------" $boldyellow
cecho "Generating self signed SSL certificate..." $boldgreen
cecho "CSR file can also be used to be submitted for paid SSL certificates" $boldgreen
cecho "If using for paid SSL certificates be sure to keep both private key and CSR safe" $boldgreen
cecho "creating CSR File: ${vhostname}.csr" $boldgreen
cecho "creating private key: ${vhostname}.key" $boldgreen
cecho "creating self-signed SSL certificate: ${vhostname}.crt" $boldgreen
sleep 9

if [[ -z "$SELFSIGNEDSSL_O" ]]; then
  SELFSIGNEDSSL_O="$vhostname"
else
  SELFSIGNEDSSL_O="$SELFSIGNEDSSL_O"
fi

if [[ -z "$SELFSIGNEDSSL_OU" ]]; then
  SELFSIGNEDSSL_OU="$vhostname"
else
  SELFSIGNEDSSL_OU="$SELFSIGNEDSSL_OU"
fi

if [[ "$SELFSIGNEDSSL_ECDSA" = [yY] ]]; then
  # self-signed ssl cert with SANs for ECDSA
cat > "$ssl_tmp/reqecc.cnf" <<EOF
[req]
default_bits       = 2048
distinguished_name = req_distinguished_name
req_extensions     = v3_req
prompt = no
[req_distinguished_name]
C = ${SELFSIGNEDSSL_C}
ST = ${SELFSIGNEDSSL_ST}
L = ${SELFSIGNEDSSL_L}
O = ${vhostname}
OU = ${vhostname}
CN = ${vhostname}
[v3_req]
keyUsage = digitalSignature
extendedKeyUsage = serverAuth
subjectAltName = @alt_names
[alt_names]
DNS.1 = ${vhostname}
DNS.2 = www.${vhostname}
EOF

cat > "$ssl_tmp/v3extecc.cnf" <<EOF
authorityKeyIdentifier=keyid,issuer
basicConstraints=CA:FALSE
keyUsage = digitalSignature, nonRepudiation
subjectAltName = @alt_names

[alt_names]
DNS.1 = ${vhostname}
DNS.2 = www.${vhostname}
EOF

  openssl ecparam -out ${vhostname}.key -name prime256v1 -genkey
  openssl req -new -sha256 -key ${vhostname}.key -nodes -out ${vhostname}.csr -config "$ssl_tmp/reqecc.cnf"
  openssl x509 -req -days 36500 -sha256 -in ${vhostname}.csr -signkey ${vhostname}.key -out ${vhostname}.crt -extfile "$ssl_tmp/v3extecc.cnf"
  openssl x509 -noout -text < ${vhostname}.crt

else
  # self-signed ssl cert with SANs
cat > "$ssl_tmp/req.cnf" <<EOF
[req]
default_bits       = 2048
distinguished_name = req_distinguished_name
req_extensions     = v3_req
prompt = no
[req_distinguished_name]
C = ${SELFSIGNEDSSL_C}
ST = ${SELFSIGNEDSSL_ST}
L = ${SELFSIGNEDSSL_L}
O = ${vhostname}
OU = ${vhostname}
CN = ${vhostname}
[v3_req]
keyUsage = keyEncipherment, dataEncipherment
extendedKeyUsage = serverAuth
subjectAltName = @alt_names
[alt_names]
DNS.1 = ${vhostname}
DNS.2 = www.${vhostname}
EOF

cat > "$ssl_tmp/v3ext.cnf" <<EOF
authorityKeyIdentifier=keyid,issuer
basicConstraints=CA:FALSE
keyUsage = digitalSignature, nonRepudiation, keyEncipherment, dataEncipherment
subjectAltName = @alt_names

[alt_names]
DNS.1 = ${vhostname}
DNS.2 = www.${vhostname}
EOF
  echo
  cat "$ssl_tmp/req.cnf"
  echo
  cat "$ssl_tmp/v3ext.cnf"
  echo
  openssl req -new -newkey rsa:2048 -sha256 -nodes -out ${vhostname}.csr -keyout ${vhostname}.key -config "$ssl_tmp/req.cnf"
  # openssl req -new -newkey rsa:2048 -sha256 -nodes -out ${vhostname}.csr -keyout ${vhostname}.key -subj "/C=${SELFSIGNEDSSL_C}/ST=${SELFSIGNEDSSL_ST}/L=${SELFSIGNEDSSL_L}/O=${vhostname}/OU=${vhostname}/CN=${vhostname}"
  openssl req -noout -text -in ${vhostname}.csr | grep DNS
  openssl x509 -req -days 36500 -sha256 -in ${vhostname}.csr -signkey ${vhostname}.key -out ${vhostname}.crt -extfile "$ssl_tmp/v3ext.cnf"
  # openssl req -x509 -nodes -days 36500 -sha256 -newkey rsa:2048 -keyout ${vhostname}.key -out ${vhostname}.crt -config "$ssl_tmp/req.cnf"
  
fi
rm -rf "$ssl_tmp"

if [[ ! -f "$(find /usr/local/nginx/conf/ssl -type f -name "dhparam.pem" | head -n1)" ]]; then
  echo
  cecho "---------------------------------------------------------------" $boldyellow
  cecho "Generating dhparam.pem file - can take a few minutes..." $boldgreen 
  dhparamstarttime=$(TZ=UTC date +%s.%N) 
  openssl dhparam -out dhparam.pem 2048
  dhparamendtime=$(TZ=UTC date +%s.%N)
  DHPARAMTIME=$(echo "$dhparamendtime-$dhparamstarttime"|bc)
  cecho "dhparam file generation time: $DHPARAMTIME" $boldyellow
else
  echo
  cecho "---------------------------------------------------------------" $boldyellow
  cecho "Copy/setup dhparam.pem file..." $boldgreen
  cp -a "$(find /usr/local/nginx/conf/ssl -type f -name "dhparam.pem" | head -n1)" .
fi
}

funct_nginxaddvhost() {
PUREUSER=nginx
PUREGROUP=nginx
    if [ "$SECOND_IP" ]; then
      CNIP="$SECOND_IP"
    else
      if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
        CNIP=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Nginx Vhost IP CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v3 | jq -r '.ip')
      elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
        CNIP=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Nginx Vhost IP CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
      fi
    fi
# CURRENTIP=$(echo $SSH_CLIENT | awk '{print $1}')
# CURRENTCOUNTRY=$(curl -${ipv_forceopt}s https://ipinfo.io/$CURRENTIP/country)
# Support secondary dedicated IP configuration for centmin mod
# nginx vhost generator, so out of the box, new nginx vhosts 
# generated will use the defined SECOND_IP=111.222.333.444 where
# the IP is a secondary IP addressed added to the server.
# You define SECOND_IP variable is centmin mod persistent config
# file outlined at https://centminmod.com/upgrade.html#persistent
# you manually creat the file at /etc/centminmod/custom_config.inc
# and add SECOND_IP=yoursecondary_IPaddress variable to it which
# will be registered with nginx vhost generator routine so that 
# any new nginx vhosts created via centmin.sh menu option 2 or
# /usr/bin/nv or centmin.sh menu option 22, will have pre-defined
# SECOND_IP ip address set in the nginx vhost's listen directive
#
# also check if system can resolve to a public IPv6 address to determine
# if nginx vhost should support IPv6 listen directive
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo
  echo "VPS_IPSIX_CHECK_DISABLE=$VPS_IPSIX_CHECK_DISABLE"
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] ]]; then
  IP_SYSTEM_CHECK_V4=$(curl -4s${CURL_TIMEOUTS} -A "${CURL_AGENT} Nginx Vhost Listener IPv4 CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
  IP_SYSTEM_CHECK_V6=$(curl -6s${CURL_TIMEOUTS} -A "${CURL_AGENT} Nginx Vhost Listener IPv6 CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
  if [ ! -f /usr/bin/ipcalc ]; then
    yum -q -y install ipcalc
    IP_SYSTEM_VALIDATE_V4=$(/usr/bin/ipcalc -s4c "$IP_SYSTEM_CHECK_V4" >/dev/null 2>&1; echo $?)
    IP_SYSTEM_VALIDATE_V6=$(/usr/bin/ipcalc -s6c "$IP_SYSTEM_CHECK_V6" >/dev/null 2>&1; echo $?)
  elif [ -f /usr/bin/ipcalc ]; then
    IP_SYSTEM_VALIDATE_V4=$(/usr/bin/ipcalc -s4c "$IP_SYSTEM_CHECK_V4" >/dev/null 2>&1; echo $?)
    IP_SYSTEM_VALIDATE_V6=$(/usr/bin/ipcalc -s6c "$IP_SYSTEM_CHECK_V6" >/dev/null 2>&1; echo $?)
  fi
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo "IP_SYSTEM_VALIDATE_V4=$IP_SYSTEM_VALIDATE_V4"
  echo "IP_SYSTEM_VALIDATE_V6=$IP_SYSTEM_VALIDATE_V6"
fi
if [[ -z "$SECOND_IP" ]]; then
  DEDI_IP=""
  # if VPS_IPSIX_CHECK_DISABLE=y then set default ipv4 listener
  # if VPS_IPSIX_CHECK_DISABLE != y then set listeners based on
  # IP_SYSTEM_VALIDATE_V4 and IP_SYSTEM_VALIDATE_V6 values where
  # 0 = valid and 1 = not valid
  if [[ "$VPS_IPSIX_CHECK_DISABLE" = [yY] ]]; then
    DEDI_LISTEN="listen   80;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V4" -eq '0' ]]; then
    DEDI_LISTEN="listen   80;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V4" -ne '0' ]]; then
    DEDI_LISTEN=""
  fi
  if [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V6" -eq '0' ]]; then
    DEDI_LISTEN_V6="listen   [::]:80;"
    DEDI_LISTEN_HTTPS_V6="listen   [::]:443 ssl http2;"
  elif [[ "$VPS_IPSIX_CHECK_DISABLE" != [yY] && "$IP_SYSTEM_VALIDATE_V6" -ne '0' ]]; then
    DEDI_LISTEN_V6=""
  else
    DEDI_LISTEN_V6=""
  fi
elif [[ "$SECOND_IP" ]]; then
  DEDI_IP=$(echo $(echo ${SECOND_IP}:))
  DEDI_LISTEN="listen   ${DEDI_IP}80;"
fi
if [[ "$VPS_IPSIX_CHECK_DISABLE_DEBUG" = [yY] ]]; then
  echo "DEDI_LISTEN=$DEDI_LISTEN"
  echo "DEDI_LISTEN_V6=$DEDI_LISTEN_V6"
fi

echo ""
cecho "---------------------------------------------" $boldyellow
echo

info_notice

read -ep "Enter vhost domain name to add (without www. prefix): " vhostname

   # for an internationalized domain name
   if [ ! -f /usr/bin/idn ]; then
     yum -q -y install libidn libidn-devel
   fi

# every other reason to stop is shown after the last question, so that answers fed to this menu
# never reach the main menu
if site_install_name && [ -d "/home/nginx/domains/$vhostname" ]; then
  echo ""
  cecho "-------------------------------------------------------------" $boldyellow
  cecho "vhost for $vhostname already exists" $boldwhite
  cecho "/home/nginx/domains/$vhostname already exists" $boldwhite
  cecho "if you need to delete the domain read the guide at: " $boldwhite
  cecho "centminmod.com/nginx_domain_dns_setup.html#deletevhost" $boldwhite
  cecho "-------------------------------------------------------------" $boldyellow
  echo ""
  site_install_unfinished
  exit 1
fi

# check to make sure you don't add a domain name vhost that matches
# your server main hostname setup in server_name within main hostname
# nginx vhost at /usr/local/nginx/conf/conf.d/virtual.conf
if [ -f /usr/local/nginx/conf/conf.d/virtual.conf ]; then
  CHECK_MAINHOSTNAME=$(awk '/server_name/ {print tolower($2)}' /usr/local/nginx/conf/conf.d/virtual.conf | sed -e 's|;||')
  if [[ "${CHECK_MAINHOSTNAME}" = "${vhostname}" ]]; then
    echo
    echo " Error: $vhostname is already setup for server main hostname"
    echo " at /usr/local/nginx/conf/conf.d/virtual.conf"
    echo " It is important that main server hostname be setup correctly"
    echo
    echo " As per Getting Started Guide Step 1 centminmod.com/getstarted.html"
    echo " The server main hostname needs to be unique. So please setup"
    echo " the main server name vhost properly first as per Step 1 of guide."
    echo
    echo " Aborting nginx vhost creation..."
    echo
    exit 1
  fi
fi

if [[ "$NGINX_VHOSTSSL" = [yY] ]]; then
  echo
  read -ep "Create a self-signed SSL certificate Nginx vhost? [y/n]: " vhostssl
  if [[ -f "${SCRIPT_DIR}/addons/acmetool.sh" && "$LETSENCRYPT_DETECT" = [yY] ]]; then
    read -ep "Get Letsencrypt SSL certificate Nginx vhost? [y/n]: " vhostssl_le
    if [[ "$vhostssl_le" = [yY] ]]; then
      lemsgdns
      check_dns $vhostname
      # echo
      # cecho "------------------------------------------------" $boldyellow
      # echo "Important Note For HTTPS Default Options"
      # cecho "------------------------------------------------" $boldyellow
      # echo "For HTTPS default options note you can not automatically"
      # echo "switch back to non-HTTPS mode, it will be a manual process"
      # echo "you have to do yourself. Re-running HTTP + HTTPS mode after"
      # echo "running HTTPS default will break your non-HTTPS site until"
      # echo "you manually fix it by recreating the non-HTTPS nginx vhost."
      # echo "There maybe a previous backup copy of non-HTTPS vhost at"
      # echo "/usr/local/nginx/conf/acmevhostbackup created when you first"
      # echo "switched to HTTPS default which you need to copy back to"
      # echo "/usr/local/nginx/conf/conf.d/yourdomain.com.conf"
      # cecho "------------------------------------------------" $boldyellow
      echo
      cecho "------------------------------------------------" $boldyellow
      echo "You have 4 options: "
      cecho "------------------------------------------------" $boldyellow
      echo "1. issue staging test cert with HTTP + HTTPS (untrusted)"
      echo "2. issue staging test cert with HTTPS default (untrusted)"
      echo "3. issue live cert with HTTP + HTTPS (trusted)"
      echo "4. issue live cert with HTTPS default (trusted)"
      read -ep "Enter option number 1-4: " vhostssl_opt
      if [[ "$vhostssl_opt" = '1' ]]; then
        vhostssl='le'
      elif [[ "$vhostssl_opt" = '2' ]]; then
        vhostssl='led'
      elif [[ "$vhostssl_opt" = '3' ]]; then
        vhostssl='lelive'
      elif [[ "$vhostssl_opt" = '4' ]]; then
        vhostssl='lelived'
      else
        vhostssl=invalidopt
      fi
      echo
      if [[ "$vhostssl_opt" -eq '2' || "$vhostssl_opt" -eq '4' ]] && [[ "$ISCF_ACHECK" = 'Cloudflare' || "$ISCF_ACHECK" = 'cloudflare' ]]; then
        echo "If using Cloudflare in front of site, disable CF option for"
        echo "Always Use HTTPS in CF Dashboard Crypto Tab as Nginx will do"
        echo "the non-https to https redirect on this end and not require"
        echo "Cloudflare's Always Use HTTPS. If enabled it will cause the"
        echo "error message: too many redirects"
        echo
        echo "Also change Cloudflare Flexible SSL to Full SSL non-strict mode"
        echo
        sleep 1
      fi
    fi # vhostssl_le
  fi
fi

if [[ "$vhostssl" = 'invalidopt' ]]; then
  echo
  echo "error: you entered invalid option = $vhostssl_opt"
  echo "aborting run..."
  INSTALL_SITE=invalid
  exit 2
fi

if [[ "$PUREFTPD_DISABLED" = [nN] ]]; then
  if [ ! -f /usr/sbin/cracklib-check ]; then
    yum -y -q install cracklib
  fi
  if [ ! -f /usr/bin/pwgen ]; then
    yum -y -q install pwgen
  fi
  echo
  read -ep "Create FTP username for vhost domain (enter username): " ftpuser
  read -ep "Auto generate FTP password (recommended) [y/n]: " autogenpass
  # echo

  if [[ "$autogenpass" = [yY] ]]; then
    ftppass=$(site_install_ftppass 21)
  else
    read -ep "Create FTP password for $ftpuser (enter password): " ftppass
  
    # simple password strength check
    # utilise http://cracklib.sourceforge.net/ too
    CHECKPASSWD="$(cracklib-check <<<"$ftppass")"
    okay="$(awk -F': ' '{ print $2}' <<<"$CHECKPASSWD")"
    while [[ "$okay" != "OK" ]]; do
      echo "!! password strength not strong enough !! "
      echo "!! do not use common dictionary words !! "
      echo "!! do not use short passwords !! "
      echo "!! do not use simplistic passwords !! "
      echo
      read -ep "re-enter FTP password for $ftpuser (enter password): " ftppass || [[ -n "$ftppass" ]] || site_install_no_input
      CHECKPASSWD="$(cracklib-check <<<"$ftppass")"
      okay="$(awk -F': ' '{ print $2}' <<<"$CHECKPASSWD")"
    done
  fi # autogenpass
  # stop before a password is shown
  site_install_refuse
  echo
  echo "FTP username you entered: $ftpuser"
  if [[ "$autogenpass" = [yY] ]]; then
    echo "FTP password auto generated: $ftppass"
  else
    echo "FTP password you entered: $ftppass"    
  fi
fi

echo ""

# skip pure-ftpd install/enable when pure-ftpd is disabled so adding a vhost
# does not silently re-enable the service (FTP user creation is gated below)
if [[ "$PUREFTPD_DISABLED" != [yY] ]]; then
  site_install_refuse
  pureftpinstall
fi

site_install_begin
if [ "$INSTALL_BUILT" = y ]; then

# Checking Permissions, making directories, example index.html
umask 027
mkdir -p /home/nginx/domains/$vhostname/{public,private,log,backup}
ngx_logformats

if [[ "$PUREFTPD_DISABLED" = [nN] ]]; then
  site_install_ftp
fi

cat > "/home/nginx/domains/$vhostname/public/index.html" <<END
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content="light dark">
<meta name="robots" content="noindex">
<meta name="description" content="${vhostname} nginx site generated by centminmod.com">
<title>${vhostname}</title>
<style>
:root{--bg:#fff;--alt:#f9fafb;--card:#fff;--fg:#101828;--nav:#364153;--muted:#4a5565;--faint:#6a7282;--line:#e5e7eb;--link:#155dfc;--hov:#f3f4f6;--ok-bg:#dbfce7;--ok:#016630;--ok-dot:#00a63e}
@media (prefers-color-scheme:dark){:root{--bg:#0f172b;--alt:#162034;--card:#1d293d;--fg:#fff;--nav:#cad5e2;--muted:#90a1b9;--faint:#90a1b9;--line:#314158;--link:#50a2ff;--hov:#1d293d;--ok-bg:#0f3324;--ok:#4ade80;--ok-dot:#4ade80}}
*,*::before,*::after{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.6 Inter,ui-sans-serif,system-ui,-apple-system,"Segoe UI",Roboto,"Helvetica Neue",Arial,sans-serif;-webkit-text-size-adjust:100%}
a{color:var(--link)}
a:focus-visible{outline:2px solid #2b7fff;outline-offset:2px;border-radius:6px}
.bar{position:sticky;top:0;z-index:1;background:var(--bg);border-bottom:1px solid var(--line)}
.bar .in{display:flex;align-items:center;justify-content:space-between;gap:1rem;max-width:72rem;margin:0 auto;padding:.75rem 1.5rem}
.wm{font-size:1.25rem;font-weight:700;color:var(--fg);text-decoration:none;white-space:nowrap}
.wm span{color:var(--link)}
.bar nav{flex:1}
.bar ul{display:none;gap:.25rem;margin:0;padding:0;list-style:none}
.bar ul a{display:block;padding:.45rem .75rem;border-radius:.5rem;color:var(--nav);font-size:.875rem;font-weight:500;text-decoration:none}
.bar ul a:hover{background:var(--hov);color:var(--link)}
.btn{display:inline-flex;align-items:center;padding:.5rem 1rem;border-radius:.5rem;background:#155dfc;color:#fff;font-size:.875rem;font-weight:500;text-decoration:none;white-space:nowrap}
.btn:hover{background:#1447e6}
@media (min-width:48rem){.bar ul{display:flex}}
main{max-width:48rem;margin:0 auto;padding:clamp(2.5rem,8vw,5rem) 1.5rem 3rem}
.pill{display:inline-flex;align-items:center;gap:.5rem;margin:0 0 1.25rem;padding:.3rem .85rem;border-radius:99px;background:var(--ok-bg);color:var(--ok);font-size:.875rem;font-weight:500}
.pill i{width:.5rem;height:.5rem;border-radius:50%;background:var(--ok-dot)}
h1{margin:0 0 .75rem;font-size:clamp(2rem,6vw,3rem);font-weight:700;line-height:1.1;letter-spacing:-.025em;overflow-wrap:anywhere}
.lead{margin:0 0 2.5rem;color:var(--muted);font-size:1.125rem;line-height:1.7}
h2{margin:0 0 1rem;font-size:1.5rem;font-weight:600}
ol{counter-reset:s;margin:0 0 2.5rem;padding:0;list-style:none}
ol li{counter-increment:s;position:relative;padding:0 0 1.5rem 3.25rem}
ol li::before{content:counter(s);position:absolute;left:0;top:-.1rem;display:grid;place-items:center;width:2.1rem;height:2.1rem;border-radius:50%;background:var(--card);border:2px solid #155dfc;color:var(--link);font-weight:700}
ol li:not(:last-child)::after{content:"";position:absolute;left:1rem;top:2.2rem;bottom:.2rem;width:2px;background:var(--line)}
ol b{display:block;font-size:1.0625rem;font-weight:600}
ol p{margin:.15rem 0 0;color:var(--muted)}
.res{display:grid;grid-template-columns:repeat(auto-fill,minmax(10rem,1fr));gap:.75rem;margin:0 0 2.5rem;padding:0;list-style:none}
.res a{display:block;height:100%;padding:.8rem 1rem;border:1px solid var(--line);border-radius:.75rem;background:var(--card);color:var(--fg);font-weight:600;text-decoration:none;transition:box-shadow .15s}
.res a:hover{box-shadow:0 10px 15px -3px rgba(16,24,40,.1),0 4px 6px -4px rgba(16,24,40,.1)}
.res span{display:block;color:var(--faint);font-size:.8125rem;font-weight:400}
.fine{padding:1.25rem 1.5rem;border:1px solid var(--line);border-radius:.75rem;background:var(--alt);color:var(--muted);font-size:.9375rem}
.fine p{margin:0}
.fine p+p{margin-top:.75rem}
</style>
</head>
<body>
<header class="bar">
<div class="in">
<a class="wm" href="https://centminmod.com/">Centmin <span>Mod</span></a>
<nav aria-label="Centmin Mod"><ul><li><a href="https://centminmod.com/getstarted">Get Started</a></li><li><a href="https://centminmod.com/faq">FAQ</a></li><li><a href="https://centminmod.com/changelog">Changelog</a></li><li><a href="https://community.centminmod.com/">Community</a></li></ul></nav>
<a class="btn" href="https://github.com/centminmod/centminmod">GitHub</a>
</div>
</header>
<main>
<p class="pill"><i aria-hidden="true"></i>Site is live on Nginx</p>
<h1>${vhostname}</h1>
<p class="lead">Welcome to ${vhostname}. This index.html is a placeholder page created by Centmin Mod. It can be removed.</p>
<h2>Next steps</h2>
<ol>
<li><b>Upload your site</b><p>Put your own files in this site&#39;s public web root, replacing or removing this index.html.</p></li>
<li><b>Read the Getting Started Guide</b><p>Set up domains, firewall, email and backups: <a href="https://centminmod.com/getstarted">centminmod.com/getstarted</a></p></li>
<li><b>Ask the community</b><p>Support, release news and discussion: <a href="https://community.centminmod.com/">community.centminmod.com</a></p></li>
</ol>
<h2>More Centmin Mod links</h2>
<ul class="res">
<li><a href="https://centminmod.com/">Latest version<span>centminmod.com</span></a></li>
<li><a href="https://centminmod.com/faq">FAQ<span>centminmod.com/faq</span></a></li>
<li><a href="https://centminmod.com/changelog">Changelog<span>centminmod.com/changelog</span></a></li>
<li><a href="https://blog.centminmod.com/">Blog<span>blog.centminmod.com</span></a></li>
<li><a href="https://github.com/centminmod/centminmod">GitHub<span>github.com/centminmod</span></a></li>
<li><a href="https://x.com/centminmod">X (Twitter)<span>x.com/centminmod</span></a></li>
<li><a href="https://www.facebook.com/centminmodcom">Facebook<span>facebook.com/centminmodcom</span></a></li>
</ul>
<div class="fine">
<p>For Centmin Mod LEMP stack hosting, check out <a href="https://www.digitalocean.com/?refcode=c1cb367108e8" rel="sponsored">DigitalOcean</a>.</p>
<p><strong>Disclaimer:</strong> <a href="https://centminmod.com/">Centmin Mod</a> is free, open source software for Enterprise Linux distributions such as AlmaLinux, Rocky Linux and Oracle Linux. Anyone can download and install it, and it was installed on this server by a third-party end user with no relation to Centmin Mod. Centmin Mod has no control over, and is not responsible for, the content on this site.</p>
</div>
</main>
</body>
</html>
END

    cp -R $CUR_DIR/htdocs/custom_errorpages/* /home/nginx/domains/$vhostname/public
umask 022
chown -R nginx:nginx "/home/nginx/domains/$vhostname"
find "/home/nginx/domains/$vhostname" -type d -exec chmod g+s {} \;

# Setting up Nginx mapping

if [[ "$vhostssl" = [yY] ]] || [[ "$vhostssl" = 'le' ]] || [[ "$vhostssl" = 'led' ]] || [[ "$vhostssl" = 'lelive' ]] || [[ "$vhostssl" = 'lelived' ]]; then
  sslvhost
fi

if [[ "$vhostssl" = [yY] ]] || [[ "$vhostssl" = 'le' ]] || [[ "$vhostssl" = 'led' ]] || [[ "$vhostssl" = 'lelive' ]] || [[ "$vhostssl" = 'lelived' ]]; then

  if [ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/crypto/chacha20poly1305/chacha20.c" ]; then
      # check /svr-setup/openssl-1.0.2f/crypto/chacha20poly1305/chacha20.c exists
      OPEENSSL_CFPATCHED='y'
  elif [ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/crypto/chacha/chacha_enc.c" ]; then
      # for openssl 1.1.0 native chacha20 support
      OPEENSSL_CFPATCHED='y'
  fi

if [[ "$(nginx -V 2>&1 | grep LibreSSL | head -n1)" ]] || [[ "$OPEENSSL_CFPATCHED" = [yY] ]]; then
  if [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/crypto/chacha20poly1305/chacha20.c" ]]; then
    CHACHACIPHERS='ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:'
  elif [[ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/crypto/chacha/chacha_enc.c" ]]; then
    CHACHACIPHERS='ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:'
  else
    CHACHACIPHERS='ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:'
  fi
else
  CHACHACIPHERS=""
fi

if [ -f "${DIR_TMP}/openssl-${OPENSSL_VERSION}/configdata.pm" ]; then
  DETECTOPENSSL_ONEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2)
  DETECTOPENSSL_ONEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-3 | grep -o 1.1.1)
  if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
      # openssl 1.1.0 unsupported flag enable-tlsext
      if [[ "$(grep -w 'tls1_3' "${DIR_TMP}/openssl-${OPENSSL_VERSION}/configdata.pm")" ]]; then
          TLSONETHREEOPT=' enable-tls1_3'
          TLSONETHREE_DETECT='y'
      else
          TLSONETHREEOPT=""
          TLSONETHREE_DETECT='n'
      fi
  fi
fi

if [[ "$TLSONETHREE_DETECT" = [yY] ]]; then
  TLSONETHREE_CIPHERS='TLS13-AES-128-GCM-SHA256:TLS13-AES-256-GCM-SHA384:TLS13-CHACHA20-POLY1305-SHA256:TLS13-AES-128-CCM-8-SHA256:TLS13-AES-128-CCM-SHA256:'
else
  TLSONETHREE_CIPHERS=""
fi

if [[ "$(nginx -V 2>&1 | grep -Eo 'with-http_v2_module')" = 'with-http_v2_module' ]] && [[ "$(nginx -V 2>&1 | grep -Eo 'with-http_spdy_module')" = 'with-http_spdy_module' ]]; then
  HTTPTWO=y
  LISTENOPT='ssl spdy http2'
  COMP_HEADER='spdy_headers_comp 5'
  SPDY_HEADER='add_header Alternate-Protocol  443:npn-spdy/3;'
  # removed in nginx 1.19.7+
  # http://hg.nginx.org/nginx/rev/827202ca1269
  # http://hg.nginx.org/nginx/rev/f790816a0e87
  #HTTPTWO_MAXFIELDSIZE='http2_max_field_size 16k;'
  #HTTPTWO_MAXHEADERSIZE='http2_max_header_size 32k;'
  #HTTPTWO_MAXREQUESTS='http2_max_requests 50000;'
elif [[ "$(nginx -V 2>&1 | grep -Eo 'with-http_v2_module')" = 'with-http_v2_module' ]]; then
  HTTPTWO=y
    # check if backlogg directive is supported for listen 443 port - only needs to be added once globally for all nginx vhosts
    # CHECK_HTTPSBACKLOG=$(grep -rn listen /usr/local/nginx/conf/conf.d/ | grep -v '#' | grep 443 | grep ' ssl' | grep ' http2' | grep backlog | awk -F ':  ' '{print $2}' | grep -o backlog)
    # if [[ "$CHECK_HTTPSBACKLOG" != 'backlog' ]]; then
    #   if [[ ! -f /proc/user_beancounters ]]; then
    #       GETSOMAXCON_VALUE=$(sysctl net.core.somaxconn | awk -F  '= ' '{print $2}')
    #       SET_NGINXBACKLOG=$(($GETSOMAXCON_VALUE/16))
    #       ADD_BACKLOG=" backlog=$SET_NGINXBACKLOG"
    #   fi
    # fi
    if [[ "$(grep -rn listen /usr/local/nginx/conf/conf.d/*.conf | grep -v '#' | grep 443 | grep ' ssl' | grep -m1 -o reuseport )" != 'reuseport' ]]; then
      # check if reuseport is supported for listen 443 port - only needs to be added once globally for all nginx vhosts
      if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
        NGXVHOST_CHECKREUSEPORT=$(grep --color -Ro SO_REUSEPORT /usr/src/kernels | head -n1 | awk -F ":" '{print $2}')
      fi
      if [[ "$NGXVHOST_CHECKREUSEPORT" = 'SO_REUSEPORT' ]] || [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        ADD_REUSEPORT=' reuseport'
      else
        ADD_REUSEPORT=""
      fi
      LISTENOPT="ssl http2${ADD_REUSEPORT}${ADD_BACKLOG}"
    else
      LISTENOPT="ssl http2${ADD_BACKLOG}"
    fi
  COMP_HEADER='#spdy_headers_comp 5'
  SPDY_HEADER='#add_header Alternate-Protocol  443:npn-spdy/3;'
  # removed in nginx 1.19.7+
  # http://hg.nginx.org/nginx/rev/827202ca1269
  # http://hg.nginx.org/nginx/rev/f790816a0e87
  #HTTPTWO_MAXFIELDSIZE='http2_max_field_size 16k;'
  #HTTPTWO_MAXHEADERSIZE='http2_max_header_size 32k;'
  #HTTPTWO_MAXREQUESTS='http2_max_requests 50000;'
else
  HTTPTWO=y
  LISTENOPT='ssl http2'
  COMP_HEADER='#spdy_headers_comp 5'
  SPDY_HEADER='#add_header Alternate-Protocol  443:npn-spdy/3;'
fi

if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
  if [[ -f /usr/bin/php82 && -f /usr/bin/php81 && -f /usr/bin/php80 && ! -f /usr/bin/php74 && ! -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php82-remi.conf;
    #include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;'
  elif [[ ! -f /usr/bin/php82 && -f /usr/bin/php81 && -f /usr/bin/php80 && ! -f /usr/bin/php74 && ! -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;'
  elif [[ ! -f /usr/bin/php82 && -f /usr/bin/php81 && ! -f /usr/bin/php80 && ! -f /usr/bin/php74 && ! -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php81-remi.conf;'
  elif [[ ! -f /usr/bin/php82 && ! -f /usr/bin/php81 && -f /usr/bin/php80 && ! -f /usr/bin/php74 && ! -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php80-remi.conf;'
  elif [[ -f /usr/bin/php82 && -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && ! -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php82-remi.conf;
    #include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;'
  elif [[ -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && ! -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;'
  elif [[ -f /usr/bin/php80 && -f /usr/bin/php74 && ! -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;'
  elif [[ -f /usr/bin/php82 && -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php82-remi.conf;
    #include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;'
  elif [[ -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;'
  elif [[ -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;'
  elif [[ -f /usr/bin/php82 && -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php82-remi.conf;
    #include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;'
  elif [[ -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;'
  elif [[ -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;'
  elif [[ -f /usr/bin/php82 && -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php82-remi.conf;
    #include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;'
  elif [[ -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;'
  elif [[ -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;'
  elif [[ -f /usr/bin/php82 && -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php82-remi.conf;
    #include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;'
  elif [[ -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;'
  elif [[ -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;'
  elif [[ -f /usr/bin/php82 && -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php82-remi.conf;
    #include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;
    #include /usr/local/nginx/conf/php56-remi.conf;'
  elif [[ -f /usr/bin/php81 && -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php81-remi.conf;
    #include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;
    #include /usr/local/nginx/conf/php56-remi.conf;'
  elif [[ -f /usr/bin/php80 && -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php80-remi.conf;
    #include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;
    #include /usr/local/nginx/conf/php56-remi.conf;'
  elif [[ -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;
    #include /usr/local/nginx/conf/php56-remi.conf;'
  elif [[ -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;'
  elif [[ -f /usr/bin/php74 && -f /usr/bin/php73 && -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;'
  elif [[ -f /usr/bin/php74 && -f /usr/bin/php73 && ! -f /usr/bin/php72 && ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php74-remi.conf;
    #include /usr/local/nginx/conf/php73-remi.conf;'
  elif [[ -f /usr/bin/php73 && -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php73-remi.conf;
    #include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;
    #include /usr/local/nginx/conf/php56-remi.conf;'
  elif [[ -f /usr/bin/php72 && -f /usr/bin/php71 && -f /usr/bin/php70 && -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php72-remi.conf;
    #include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;
    #include /usr/local/nginx/conf/php56-remi.conf;'
  elif [[ -f /usr/bin/php71 && -f /usr/bin/php70 && -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;
    #include /usr/local/nginx/conf/php56-remi.conf;'
  elif [[ -f /usr/bin/php71 && -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php71-remi.conf;
    #include /usr/local/nginx/conf/php70-remi.conf;'
  elif [[ -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php71-remi.conf;'
  elif [[ ! -f /usr/bin/php71 && -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php70-remi.conf;'
  elif [[ ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES='#include /usr/local/nginx/conf/php56-remi.conf;'
  elif [[ ! -f /usr/bin/php71 && ! -f /usr/bin/php70 && ! -f /usr/bin/php56 ]]; then
    MULTIPHP_INCLUDES=""
  fi
fi # centos 7 only

if [[ "$VHOST_PRESTATICINC" = [yY] ]]; then
  PRESTATIC_INCLUDES="include /usr/local/nginx/conf/pre-staticfiles-local-${vhostname}.conf;
  include /usr/local/nginx/conf/pre-staticfiles-global.conf;"
  touch "/usr/local/nginx/conf/pre-staticfiles-local-${vhostname}.conf"
  touch /usr/local/nginx/conf/pre-staticfiles-global.conf
else
  PRESTATIC_INCLUDES=""
fi

if [[ "$VHOST_CFAUTHORIGINPULL" = [yY] ]]; then
  CFAUTHORIGINPULL_INCLUDES="# cloudflare authenticated origin pull cert community.centminmod.com/threads/13847/
  #ssl_client_certificate /usr/local/nginx/conf/ssl/cloudflare/$vhostname/origin.crt;
  #ssl_verify_client on;"
else
  CFAUTHORIGINPULL_INCLUDES=""
fi

# main non-ssl vhost at yourdomain.com.conf
cat > "/usr/local/nginx/conf/conf.d/$vhostname.conf"<<ENSS
# Centmin Mod Getting Started Guide
# must read https://centminmod.com/getstarted.html

# redirect from non-www to www 
# uncomment, save file and restart Nginx to enable
# if unsure use return 302 before using return 301
#server {
#            listen   ${DEDI_IP}80;
#            $DEDI_LISTEN_V6
#            server_name $vhostname;
#            return 301 \$scheme://www.${vhostname}\$request_uri;
#       }

server {
  $DEDI_LISTEN
  $DEDI_LISTEN_V6
  server_name $vhostname www.$vhostname;

# ngx_pagespeed & ngx_pagespeed handler
#include /usr/local/nginx/conf/pagespeed.conf;
#include /usr/local/nginx/conf/pagespeedhandler.conf;
#include /usr/local/nginx/conf/pagespeedstatslog.conf;

  #add_header X-Frame-Options SAMEORIGIN;
  add_header X-Xss-Protection "1; mode=block" always;
  add_header X-Content-Type-Options "nosniff" always;
  #add_header Referrer-Policy "strict-origin-when-cross-origin";
  #add_header Permissions-Policy "accelerometer=(), camera=(), geolocation=(), gyroscope=(), magnetometer=(), microphone=(), payment=(), usb=()";

  # limit_conn limit_per_ip 16;
  # ssi  on;

  access_log /home/nginx/domains/$vhostname/log/access.log $NGX_LOGFORMAT buffer=256k flush=5m;
  #access_log /home/nginx/domains/$vhostname/log/access.json main_json buffer=256k flush=5m;
  error_log /home/nginx/domains/$vhostname/log/error.log;

  include /usr/local/nginx/conf/autoprotect/$vhostname/autoprotect-$vhostname.conf;
  root /home/nginx/domains/$vhostname/public;
  # uncomment cloudflare.conf include if using cloudflare for
  # server and/or vhost site
  #include /usr/local/nginx/conf/cloudflare.conf;
  include /usr/local/nginx/conf/503include-main.conf;

  # prevent access to ./directories and files
  #location ~ (?:^|/)\. {
  # deny all;
  #}

  location / {
  include /usr/local/nginx/conf/503include-only.conf;

# block common exploits, sql injections etc
#include /usr/local/nginx/conf/block.conf;

  # Enables directory listings when index file not found
  #autoindex  on;

  # Shows file listing times as local time
  #autoindex_localtime on;

  # Wordpress Permalinks example
  #try_files \$uri \$uri/ /index.php?q=\$uri&\$args;

  }

  include /usr/local/nginx/conf/php.conf;
  ${MULTIPHP_INCLUDES}
  ${PRESTATIC_INCLUDES}
  include /usr/local/nginx/conf/staticfiles.conf;
  include /usr/local/nginx/conf/drop.conf;
  #include /usr/local/nginx/conf/errorpage.conf;
  include /usr/local/nginx/conf/vts_server.conf;
}
ENSS

# separate ssl vhost at yourdomain.com.ssl.conf
nginx_httptwo_directive
cat > "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"<<ESS
# Centmin Mod Getting Started Guide
# must read https://centminmod.com/getstarted.html
# For HTTP/2 SSL Setup
# read https://centminmod.com/letsencrypt-freessl.html

# redirect from www to non-www  forced SSL
# uncomment, save file and restart Nginx to enable
# if unsure use return 302 before using return 301
# server {
#       listen   ${DEDI_IP}80;
#       $DEDI_LISTEN_V6
#       server_name ${vhostname} www.${vhostname};
#       return 302 https://\$server_name\$request_uri;
# }

server {
  listen ${DEDI_IP}443 $LISTENOPT;
  $DEDI_LISTEN_HTTPS_V6
  $HTTPTWO_ON
  server_name $vhostname www.$vhostname;

  ssl_dhparam /usr/local/nginx/conf/ssl/${vhostname}/dhparam.pem;
  ssl_certificate      /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt;
  ssl_certificate_key  /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key;
  include /usr/local/nginx/conf/ssl_include.conf;

  $CFAUTHORIGINPULL_INCLUDES
  $HTTPTWO_MAXFIELDSIZE
  $HTTPTWO_MAXHEADERSIZE
  $HTTPTWO_MAXREQUESTS
  # mozilla recommended
  ssl_ciphers ${TLSONETHREE_CIPHERS}ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:DHE-RSA-AES128-GCM-SHA256:DHE-RSA-AES256-GCM-SHA384;
  ssl_prefer_server_ciphers   on;
  $SPDY_HEADER

  # before enabling HSTS line below read centminmod.com/nginx_domain_dns_setup.html#hsts
  #add_header Strict-Transport-Security "max-age=31536000; includeSubdomains;";
  #add_header X-Frame-Options SAMEORIGIN;
  add_header X-Xss-Protection "1; mode=block" always;
  add_header X-Content-Type-Options "nosniff" always;
  #add_header Referrer-Policy "strict-origin-when-cross-origin";
  #add_header Permissions-Policy "accelerometer=(), camera=(), geolocation=(), gyroscope=(), magnetometer=(), microphone=(), payment=(), usb=()";
  $COMP_HEADER;
  ssl_buffer_size 16k;
  ssl_session_tickets on;
  
  # enable ocsp stapling
  #resolver 8.8.8.8 8.8.4.4 1.1.1.1 1.0.0.1 valid=10m;
  #resolver_timeout 10s;
  #ssl_stapling off;
  #ssl_stapling_verify off;
  #ssl_trusted_certificate /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-trusted.crt;

# ngx_pagespeed & ngx_pagespeed handler
#include /usr/local/nginx/conf/pagespeed.conf;
#include /usr/local/nginx/conf/pagespeedhandler.conf;
#include /usr/local/nginx/conf/pagespeedstatslog.conf;

  # limit_conn limit_per_ip 16;
  # ssi  on;

  access_log /home/nginx/domains/$vhostname/log/access.log $NGX_LOGFORMAT buffer=256k flush=5m;
  #access_log /home/nginx/domains/$vhostname/log/access.json main_json buffer=256k flush=5m;
  error_log /home/nginx/domains/$vhostname/log/error.log;

  include /usr/local/nginx/conf/autoprotect/$vhostname/autoprotect-$vhostname.conf;
  root /home/nginx/domains/$vhostname/public;
  # uncomment cloudflare.conf include if using cloudflare for
  # server and/or vhost site
  #include /usr/local/nginx/conf/cloudflare.conf;
  include /usr/local/nginx/conf/503include-main.conf;

  location / {
  include /usr/local/nginx/conf/503include-only.conf;

# block common exploits, sql injections etc
#include /usr/local/nginx/conf/block.conf;

  # Enables directory listings when index file not found
  #autoindex  on;

  # Shows file listing times as local time
  #autoindex_localtime on;

  # Wordpress Permalinks example
  #try_files \$uri \$uri/ /index.php?q=\$uri&\$args;

  }

  include /usr/local/nginx/conf/php.conf;
  ${MULTIPHP_INCLUDES}
  ${PRESTATIC_INCLUDES}
  include /usr/local/nginx/conf/staticfiles.conf;
  include /usr/local/nginx/conf/drop.conf;
  #include /usr/local/nginx/conf/errorpage.conf;
  include /usr/local/nginx/conf/vts_server.conf;
}
ESS

else

cat > "/usr/local/nginx/conf/conf.d/$vhostname.conf"<<END
# Centmin Mod Getting Started Guide
# must read https://centminmod.com/getstarted.html

# redirect from non-www to www 
# uncomment, save file and restart Nginx to enable
# if unsure use return 302 before using return 301
#server {
#            listen   ${DEDI_IP}80;
#            $DEDI_LISTEN_V6
#            server_name $vhostname;
#            return 301 \$scheme://www.${vhostname}\$request_uri;
#       }

server {
  $DEDI_LISTEN
  $DEDI_LISTEN_V6
  server_name $vhostname www.$vhostname;

# ngx_pagespeed & ngx_pagespeed handler
#include /usr/local/nginx/conf/pagespeed.conf;
#include /usr/local/nginx/conf/pagespeedhandler.conf;
#include /usr/local/nginx/conf/pagespeedstatslog.conf;

  #add_header X-Frame-Options SAMEORIGIN;
  add_header X-Xss-Protection "1; mode=block" always;
  add_header X-Content-Type-Options "nosniff" always;
  #add_header Referrer-Policy "strict-origin-when-cross-origin";
  #add_header Permissions-Policy "accelerometer=(), camera=(), geolocation=(), gyroscope=(), magnetometer=(), microphone=(), payment=(), usb=()";

  # limit_conn limit_per_ip 16;
  # ssi  on;

  access_log /home/nginx/domains/$vhostname/log/access.log $NGX_LOGFORMAT buffer=256k flush=5m;
  #access_log /home/nginx/domains/$vhostname/log/access.json main_json buffer=256k flush=5m;
  error_log /home/nginx/domains/$vhostname/log/error.log;

  include /usr/local/nginx/conf/autoprotect/$vhostname/autoprotect-$vhostname.conf;
  root /home/nginx/domains/$vhostname/public;
  # uncomment cloudflare.conf include if using cloudflare for
  # server and/or vhost site
  #include /usr/local/nginx/conf/cloudflare.conf;
  include /usr/local/nginx/conf/503include-main.conf;

  location / {
  include /usr/local/nginx/conf/503include-only.conf;

# block common exploits, sql injections etc
#include /usr/local/nginx/conf/block.conf;

  # Enables directory listings when index file not found
  #autoindex  on;

  # Shows file listing times as local time
  #autoindex_localtime on;

  # Wordpress Permalinks example
  #try_files \$uri \$uri/ /index.php?q=\$uri&\$args;

  }

  include /usr/local/nginx/conf/php.conf;
  ${MULTIPHP_INCLUDES}
  ${PRESTATIC_INCLUDES}
  include /usr/local/nginx/conf/staticfiles.conf;
  include /usr/local/nginx/conf/drop.conf;
  #include /usr/local/nginx/conf/errorpage.conf;
  include /usr/local/nginx/conf/vts_server.conf;
}
END

fi

# enable / uncomment try_files line
if [[ "$ENABLE_TRYFILES" = [yY] ]]; then
  if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
    sed -i 's|#try_files|try_files|'  "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"
  fi
  if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.conf" ]; then
    sed -i 's|#try_files|try_files|'  "/usr/local/nginx/conf/conf.d/${vhostname}.conf"
  fi
fi

echo 
cecho "-------------------------------------------------------------" $boldyellow
if [ -f "${SCRIPT_DIR}/tools/autoprotect.sh" ]; then
  "${SCRIPT_DIR}/tools/autoprotect.sh"
fi

INSTALL_SITE=ok
if site_install_nginx_test; then
  echo
  cmservice nginx reload || INSTALL_SITE=failed
else
  INSTALL_SITE=failed
fi
echo
site_install_check "$vhostssl"

# check if Centmin Mod fail2ban implementation is running
# if running, restart fail2ban on new nginx vhost creation
# to register it's logpathw ith fail2ban
if systemctl is-active fail2ban >/dev/null 2>&1; then
  if [ -f "${SCRIPT_DIR}/tools/fail2ban-register-vhost.sh" ]; then
  "${SCRIPT_DIR}/tools/fail2ban-register-vhost.sh" "${vhostname}"
  fi
fi

if [[ "$PUREFTPD_DISABLED" = [nN] ]]; then
  cmservice pure-ftpd restart
fi

if [[ "$LETSENCRYPT_DETECT" = [yY] && "$INSTALL_SITE" = ok ]]; then
  if [ -f "${SCRIPT_DIR}/addons/acmetool.sh" ] && [[ "$vhostssl" = 'le' ]]; then
    echo
    cecho "-------------------------------------------------------------" $boldyellow
    echo "ok: ${SCRIPT_DIR}/addons/acmetool.sh"
    chmod +x "${SCRIPT_DIR}/addons/acmetool.sh"
    echo ""${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname""
    "${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" && INSTALL_TLS=ok
    cecho "-------------------------------------------------------------" $boldyellow
    echo
  elif [ -f "${SCRIPT_DIR}/addons/acmetool.sh" ] && [[ "$vhostssl" = 'led' ]]; then
    echo
    cecho "-------------------------------------------------------------" $boldyellow
    echo "ok: ${SCRIPT_DIR}/addons/acmetool.sh"
    chmod +x "${SCRIPT_DIR}/addons/acmetool.sh"
    echo ""${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" d"
    "${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" d && INSTALL_TLS=ok
    cecho "-------------------------------------------------------------" $boldyellow
    echo
  elif [ -f "${SCRIPT_DIR}/addons/acmetool.sh" ] && [[ "$vhostssl" = 'lelive' ]]; then
    echo
    cecho "-------------------------------------------------------------" $boldyellow
    echo "ok: ${SCRIPT_DIR}/addons/acmetool.sh"
    chmod +x "${SCRIPT_DIR}/addons/acmetool.sh"
    echo ""${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" live"
    "${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" live && INSTALL_TLS=ok
    cecho "-------------------------------------------------------------" $boldyellow
    echo
  elif [ -f "${SCRIPT_DIR}/addons/acmetool.sh" ] && [[ "$vhostssl" = 'lelived' ]]; then
    echo
    cecho "-------------------------------------------------------------" $boldyellow
    echo "ok: ${SCRIPT_DIR}/addons/acmetool.sh"
    chmod +x "${SCRIPT_DIR}/addons/acmetool.sh"
    echo ""${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" lived"
    "${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" lived && INSTALL_TLS=ok
    cecho "-------------------------------------------------------------" $boldyellow
    echo
  fi
  # run lestdebug.net API check
  if [[ "$vhostssl" = 'le' || "$vhostssl" = 'led' || "$vhostssl" = 'lelive' || "$vhostssl" = 'lelived' ]]; then
    run_letsdebug "$vhostname"
  fi
fi

# nginx 1.25.1+ vhost corrections
# DETECT_NGXVER_INITIAL_INSTALL=$(echo "$(nginx -v 2>&1 | awk -F "/" '{print $2}' | head -n1 | awk '{print $1}')" | awk -F'.' '{printf "%s%03d%03d\n", $1, $2, $3}')
# nginx_deprecate_httptwo_param_fix

echo 
if [[ "$PUREFTPD_DISABLED" = [nN] && "$INSTALL_FTP" != ok ]]; then
  site_install_ftp_failed
elif [[ "$PUREFTPD_DISABLED" = [nN] ]]; then
cecho "-------------------------------------------------------------" $boldyellow
  if [[ "$DEMO_MODE" = [yY] ]]; then
    echo "FTP hostname : xxx.xxx.xxx.xxx"
  else
    echo "FTP hostname : $CNIP"
  fi
echo "FTP port : 21"
echo "FTP mode : FTP (explicit SSL)"
echo "FTP Passive (PASV) : ensure is checked/enabled"
echo "FTP username created for $vhostname : $ftpuser"
echo "FTP password created for $vhostname : $ftppass"
fi
cecho "-------------------------------------------------------------" $boldyellow
if [[ "$INSTALL_SITE" = ok ]]; then
  cecho "vhost for $vhostname created successfully" $boldwhite
else
  cecho "vhost for $vhostname FAILED, see the messages above" $boldyellow
fi
nginx_auditd_sync
echo
cecho "domain: http://$vhostname" $boldyellow
cecho "vhost conf file for $vhostname created: /usr/local/nginx/conf/conf.d/$vhostname.conf" $boldwhite
if [[ "$NGINX_VHOSTSSL" = [yY] && "$vhostssl" = [yY] ]] || [[ "$NGINX_VHOSTSSL" = [yY] && "$vhostssl" = 'le' ]] || [[ "$NGINX_VHOSTSSL" = [yY] && "$vhostssl" = 'led' ]] || [[ "$NGINX_VHOSTSSL" = [yY] && "$vhostssl" = 'lelive' ]] || [[ "$NGINX_VHOSTSSL" = [yY] && "$vhostssl" = 'lelived' ]]; then
  echo
  if [[ "$INSTALL_TLS" = ok ]]; then
    cecho "vhost ssl for $vhostname created successfully" $boldwhite
  else
    site_install_tls_failed "$vhostssl" "${SCRIPT_DIR}/addons/acmetool.sh"
  fi
  echo
  cecho "domain: https://$vhostname" $boldyellow
  cecho "vhost ssl conf file for $vhostname created: /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" $boldwhite
  cecho "/usr/local/nginx/conf/ssl_include.conf created" $boldwhite
  cecho "Self-signed SSL Certificate: /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt" $boldyellow
  cecho "SSL Private Key: /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key" $boldyellow
  cecho "SSL CSR File: /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.csr" $boldyellow
  cecho "Backup SSL Private Key: /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-backup.key" $boldyellow
  cecho "Backup SSL CSR File: /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}-backup.csr" $boldyellow    
  if [[ "$LETSENCRYPT_DETECT" = [yY] ]]; then
    cecho "letsdebug API check log: ${CENTMINLOGDIR}/letsdebug-${vhostname}-${DT}.log" $boldyellow
  fi
fi
echo
cecho "upload files to /home/nginx/domains/$vhostname/public" $boldwhite
cecho "vhost log files directory is /home/nginx/domains/$vhostname/log" $boldwhite

echo
cecho "-------------------------------------------------------------" $boldyellow
cecho "Current vhost listing at: /usr/local/nginx/conf/conf.d/" $boldwhite
echo
ls -Alhrt /usr/local/nginx/conf/conf.d/ | awk '{ printf "%-4s%-4s%-8s%-6s %s\n", $6, $7, $8, $5, $9 }'

if [[ "$vhostssl" = [yY] ]] || [[ "$vhostssl" = 'le' ]] || [[ "$vhostssl" = 'led' ]] || [[ "$vhostssl" = 'lelive' ]] || [[ "$vhostssl" = 'lelived' ]]; then
echo
cecho "-------------------------------------------------------------" $boldyellow
cecho "Current vhost ssl files listing at: /usr/local/nginx/conf/ssl/${vhostname}" $boldwhite
echo
ls -Alhrt /usr/local/nginx/conf/ssl/${vhostname} | awk '{ printf "%-4s%-4s%-8s%-6s %s\n", $6, $7, $8, $5, $9 }'
fi

if [[ "$vhostssl_opt" -eq '2' || "$vhostssl_opt" -eq '4' ]] && [[ "$ISCF_ACHECK" = 'Cloudflare' || "$ISCF_ACHECK" = 'cloudflare' ]]; then
  cecho "-------------------------------------------------------------" $boldyellow
  echo "If using Cloudflare in front of site, disable CF option for"
  echo "Always Use HTTPS in CF Dashboard Crypto Tab as Nginx will do"
  echo "the non-https to https redirect on this end and not require"
  echo "Cloudflare's Always Use HTTPS. If enabled it will cause the"
  echo "error message: too many redirects"
  echo
  echo "Also change Cloudflare Flexible SSL to Full SSL non-strict mode"
fi

echo
{
cecho "-------------------------------------------------------------" $boldyellow
cecho "Commands to remove ${vhostname}" $boldwhite
echo
cecho " if grep -lE '^[^#]*(/home/nginx/domains/|/usr/local/nginx/conf/(ssl|wpincludes)/)${vhostname//./[.]}([^A-Za-z0-9._-]|\$)' /usr/local/nginx/conf/conf.d/*.conf /usr/local/nginx/conf/ssl/*/*.crt.key.conf 2>/dev/null | grep -vE '/${vhostname//./[.]}(/[^/]*|([.]ssl)?[.]conf)\$'; then" $boldwhite
cecho " echo 'Nothing was removed. The nginx config files above still use files of ${vhostname}'" $boldwhite
cecho " else" $boldwhite
if [[ "$PUREFTPD_DISABLED" = [nN] && "$INSTALL_FTP" != nouser ]]; then
cecho "pure-pw userdel $ftpuser && pure-pw mkdb" $boldwhite
fi
cecho " rm -rf /usr/local/nginx/conf/conf.d/$vhostname.conf" $boldwhite
# if [[ "$vhostssl" = [yY] ]] || [[ "$vhostssl" = 'le' ]] || [[ "$vhostssl" = 'led' ]] || [[ "$vhostssl" = 'lelive' ]] || [[ "$vhostssl" = 'lelived' ]]; then
cecho " rm -rf /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" $boldwhite
# fi
cecho " rm -rf /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt" $boldwhite
cecho " rm -rf /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key" $boldwhite
cecho " rm -rf /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.csr" $boldwhite
cecho " rm -rf /usr/local/nginx/conf/ssl/${vhostname}" $boldwhite
cecho " rm -rf /home/nginx/domains/$vhostname" $boldwhite
cecho " rm -rf /root/.acme.sh/$vhostname" $boldwhite
cecho " rm -rf /root/.acme.sh/${vhostname}_ecc" $boldwhite
cecho " rm -rf /usr/local/nginx/conf/pre-staticfiles-local-${vhostname}.conf" $boldwhite
cecho " nginx -t && service nginx restart" $boldwhite
cecho " fi" $boldwhite
cecho "-------------------------------------------------------------" $boldyellow
if [[ "$INSTALL_SITE" = ok ]]; then
  cecho "vhost for $vhostname setup successfully" $boldwhite
else
  cecho "vhost for $vhostname setup FAILED" $boldyellow
fi
cecho "$vhostname setup info log saved at: " $boldwhite
cecho ""${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_addvhost.log"" $boldwhite
cecho "-------------------------------------------------------------" $boldyellow
echo ""
} | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_addvhost-remove-cmds-${vhostname}.log" || INSTALL_LOG=failed

  # control variables after vhost creation
  # whether cloudflare.conf include file is uncommented (enabled) or commented out (disabled)
  if [[ "$VHOSTCTRL_CLOUDFLAREINC" = [yY] ]]; then
    if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
      sed -i "s|^  #include \/usr\/local\/nginx\/conf\/cloudflare.conf;|  include \/usr\/local\/nginx\/conf\/cloudflare.conf;|g" "/usr/local/nginx/conf/conf.d/$vhostname.conf"
    fi
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
      sed -i "s|^  #include \/usr\/local\/nginx\/conf\/cloudflare.conf;|  include \/usr\/local\/nginx\/conf\/cloudflare.conf;|g" "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"
    fi
  fi
  # whether autoprotect-$vhostname.conf include file is uncommented (enabled) or commented out (disabled)
  if [[ "$VHOSTCTRL_AUTOPROTECTINC" = [nN] ]]; then
    if [ -f "/usr/local/nginx/conf/autoprotect/$vhostname/autoprotect-$vhostname.conf" ]; then
      if [ -f "/usr/local/nginx/conf/conf.d/$vhostname.conf" ]; then
        sed -i "s|^  include \/usr\/local\/nginx\/conf\/autoprotect\/$vhostname\/autoprotect-$vhostname.conf;|  #include \/usr\/local\/nginx\/conf\/autoprotect\/$vhostname\/autoprotect-$vhostname.conf;|g" "/usr/local/nginx/conf/autoprotect/$vhostname/autoprotect-$vhostname.conf"
      fi
      if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
        sed -i "s|^  include \/usr\/local\/nginx\/conf\/autoprotect\/$vhostname\/autoprotect-$vhostname.conf;|  #include \/usr\/local\/nginx\/conf\/autoprotect\/$vhostname\/autoprotect-$vhostname.conf;|g" "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf"
      fi
    fi
  fi
  # nginx was reloaded before the include changes above: reload so they apply now
  if [[ "$VHOSTCTRL_CLOUDFLAREINC" = [yY] || "$VHOSTCTRL_AUTOPROTECTINC" = [nN] ]]; then
    if site_install_nginx_test >/dev/null; then
      cmservice nginx reload >/dev/null 2>&1 || INSTALL_SITE=failed
    else
      cecho "nginx -t failed after the VHOSTCTRL include changes, nginx not reloaded" $boldyellow
      INSTALL_SITE=failed
    fi
  fi

else

echo ""
cecho "-------------------------------------------------------------" $boldyellow
cecho "vhost for $vhostname already exists" $boldwhite
cecho "/home/nginx/domains/$vhostname already exists" $boldwhite
cecho "-------------------------------------------------------------" $boldyellow
echo ""

fi


}