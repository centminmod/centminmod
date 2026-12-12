perdbiinstall() {
    # PERLDBICHECK=$(rpm -qa perl-DBD-MySQL)
    if [[ "$CENTOS_TEN" -eq '10' ]]; then
        if [[ $(rpm -q perl-DBD-MariaDB >/dev/null 2>&1; echo $?) != '0' ]]; then
            yum${CACHESKIP} -q -y install perl-DBD-MariaDB --disableplugin=priorities
        fi
    else
        if [[ $(rpm -q perl-DBD-MySQL >/dev/null 2>&1; echo $?) != '0' ]]; then
            yum${CACHESKIP} -q -y install perl-DBD-MySQL --disableplugin=priorities
        fi
    fi
    if [[ $(rpm -q net-snmp-devel >/dev/null 2>&1; echo $?) != '0' ]]; then
        yum${CACHESKIP} -q -y install cyrus-imapd mytop net-snmp net-snmp-agent-libs net-snmp-devel --disableplugin=priorities
    fi
}


mysqlinitfix() {

if [[ -z "$(grep 'user_beancounters' /etc/init.d/mysql)" ]]; then
sed -i 's/#!\/bin\/sh/#!\/bin\/sh\nif [ -f \/proc\/user_beancounters ]; then\nulimit -s 512\nfi\n/g' /etc/init.d/mysql
fi

}

mariadb118_yuminstall() {

echo "MariaDB 11.8 Repo setup..."
echo ""

MARIADB55ARCH=`uname -m`

echo "setup /var/log/mysqld.log"
touch /var/log/mysqld.log
chown mysql:mysql /var/log/mysqld.log
chmod 600 /var/log/mysqld.log
ls -lah /var/log/mysqld.log
echo

#MDB_COUNTRY=$(curl -${ipv_forceopt}s https://ipinfo.io/geo 2>&1 | sed -e 's|[{}]||' -e 's/\(^"\|"\)//g' -e 's|,||' | awk '/country: / {print $2}')
MDB_TOTALMEM=$(($(awk '/MemTotal/ {print $2}' /proc/meminfo)/1024))
MDB_VIRTWHAT_GET=$(virt-what)
MDB_VIRTWHAT="${MDB_VIRTWHAT_GET:-d}"
MDB_DTIME=$(tail -1 /root/centminlogs/centminmod_downloadtimes_*.log)
MDB_DTIME_SEC=$(echo "$MDB_DTIME" |awk '{printf("%.2f\n",$7)}')
MDB_NTIME=$(tail -1 /root/centminlogs/centminmod_ngxinstalltime_*.log)
MDB_NTIME_SEC=$(echo "$MDB_NTIME" |awk '{printf("%.2f\n",$7)}')
if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
    MDB_GEOIP=$(curl -${ipv_forceopt}s -A "$CURL_AGENT $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED 11.8 install M:$MDB_TOTALMEM D:$MDB_DTIME_SEC N:$MDB_NTIME_SEC $MDB_VIRTWHAT $MDB_CITY $MDB_COLO" https://geoip.centminmod.com/v3 | jq -r)
elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
    MDB_GEOIP=$(curl -${ipv_forceopt}s -A "$CURL_AGENT $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED 11.8 install M:$MDB_TOTALMEM D:$MDB_DTIME_SEC N:$MDB_NTIME_SEC $MDB_VIRTWHAT $MDB_CITY $MDB_COLO" https://geoip.centminmod.com/v4 | jq -r)
fi
MDB_COUNTRY=$(echo "$MDB_GEOIP" | jq -r '.country')
MDB_CONTINENT=$(echo "$MDB_GEOIP" | jq -r '.continent')
MDB_CITY=$(echo "$MDB_GEOIP" | jq -r '.city')
MDB_COLO=$(echo "$MDB_GEOIP" | jq -r '.colo')

echo
echo "MARIADB_INSTALLTENTWO=$MARIADB_INSTALLTENTWO"
echo "MARIADB_INSTALLTENTHREE=$MARIADB_INSTALLTENTHREE"
echo "MARIADB_INSTALLTENFOUR=$MARIADB_INSTALLTENFOUR"
echo "MARIADB_INSTALLTENFIVE=$MARIADB_INSTALLTENFIVE"
echo "MARIADB_INSTALLTENSIX=$MARIADB_INSTALLTENSIX"
echo "MARIADB_INSTALLTENELEVEN=$MARIADB_INSTALLTENELEVEN"
echo "MARIADB_INSTALLELEVENFOUR=$MARIADB_INSTALLELEVENFOUR"
echo "MARIADB_INSTALLELEVENEIGHT=$MARIADB_INSTALLELEVENEIGHT"
echo

if [[ "$MARIADB_INSTALLELEVENEIGHT" = [yY] && "$MARIADB_INSTALLTENSIX" = [yY] ]]; then
    MDB_REPO_VER=11.8
elif [[ "$MARIADB_INSTALLELEVENEIGHT" = [yY] && "$MARIADB_INSTALLTENFOUR" = [yY] ]]; then
    MDB_REPO_VER=11.8
elif [[ "$MARIADB_INSTALLELEVENFOUR" = [yY] && "$MARIADB_INSTALLTENSIX" = [yY] ]]; then
    MDB_REPO_VER=11.4
elif [[ "$MARIADB_INSTALLTENELEVEN" = [yY] && "$MARIADB_INSTALLTENSIX" = [yY] ]]; then
    MDB_REPO_VER=10.11
elif [[ "$MARIADB_INSTALLELEVENFOUR" = [yY] && "$MARIADB_INSTALLTENFOUR" = [yY] ]]; then
    MDB_REPO_VER=11.4
elif [[ "$MARIADB_INSTALLTENELEVEN" = [yY] && "$MARIADB_INSTALLTENFOUR" = [yY] ]]; then
    MDB_REPO_VER=10.11
elif [[ "$MARIADB_INSTALLELEVENEIGHT" = [yY] ]]; then
    MDB_REPO_VER=11.8
elif [[ "$MARIADB_INSTALLELEVENFOUR" = [yY] ]]; then
    MDB_REPO_VER=11.4
elif [[ "$MARIADB_INSTALLTENELEVEN" = [yY] ]]; then
    MDB_REPO_VER=10.11
elif [[ "$MARIADB_INSTALLTENSIX" = [yY] ]]; then
    MDB_REPO_VER=10.6
elif [[ "$MARIADB_INSTALLTENFIVE" = [yY] ]]; then
    MDB_REPO_VER=10.5
elif [[ "$MARIADB_INSTALLTENFOUR" = [yY] ]]; then
    MDB_REPO_VER=10.4
elif [[ "$MARIADB_INSTALLTENTHREE" = [yY] ]]; then
    MDB_REPO_VER=10.3
elif [[ "$MARIADB_INSTALLTENTWO" = [yY] ]]; then
    MDB_REPO_VER=10.2
else
    MDB_REPO_VER=10.1
fi
if [[ "$CENTOS_TEN" = '10' && "$(uname -m)" == 'aarch64' ]]; then
    MDB_REPO_DIR="${MDB_REPO_VER}/rhel10-aarch64"
elif [[ "$CENTOS_TEN" = '10' && "$(uname -m)" == 'x86_64' ]]; then
    MDB_REPO_DIR="${MDB_REPO_VER}/rhel10-amd64"
elif [[ "$CENTOS_NINE" = '9' && "$(uname -m)" == 'aarch64' ]]; then
    MDB_REPO_DIR="${MDB_REPO_VER}/rhel9-aarch64"
elif [[ "$CENTOS_NINE" = '9' && "$(uname -m)" == 'x86_64' ]]; then
    MDB_REPO_DIR="${MDB_REPO_VER}/rhel9-amd64"
elif [[ "$CENTOS_EIGHT" = '8' && "$(uname -m)" == 'aarch64' ]]; then
    MDB_REPO_DIR="${MDB_REPO_VER}/rhel8-aarch64"
elif [[ "$CENTOS_EIGHT" = '8' && "$(uname -m)" == 'x86_64' ]]; then
    MDB_REPO_DIR="${MDB_REPO_VER}/rhel8-amd64"
elif [[ "$CENTOS_SEVEN" = '7' && "$(uname -m)" == 'aarch64' ]]; then
    MDB_REPO_DIR="${MDB_REPO_VER}/centos7-aarch64"
elif [[ "$CENTOS_SEVEN" = '7' && "$(uname -m)" == 'x86_64' ]]; then
    MDB_REPO_DIR="${MDB_REPO_VER}/rhel7-amd64"
fi

# MariaDB yum mirrors may have connectivity issues for servers in China (CN)
# so can use alternative mirrors for better speed and connectivity
if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
    MDB_MIRROR_BASEURL='https://mirror.rackspace.com/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
    MDB_MIRROR_BASEURL='https://mirror.djvg.sg/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
elif [[ "$MDB_COUNTRY" = 'GB' ]]; then
    MDB_MIRROR_BASEURL='https://mirror.rackspace.com/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
elif [[ "$MDB_COUNTRY" = 'HK' ]]; then
    MDB_MIRROR_BASEURL='https://mirror.rackspace.com/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
elif [[ "$MDB_COUNTRY" = 'RU' || "$MDB_CONTINENT" = 'EU' ]]; then
    MDB_MIRROR_BASEURL='https://mirror.docker.ru/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
    MDB_MIRROR_BASEURL='https://mirror.rackspace.com/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
    MDB_MIRROR_BASEURL='http://mirror.aarnet.edu.au/pub/MariaDB/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
    MDB_MIRROR_BASEURL='https://mirrors.aliyun.com/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
else
    # yum/rpm.mariadb.org redirect to mirror.mariadb.org, which can pick a
    # mirror that refuses yum (HTTP 403), so try a fixed mirror first
    MDB_MIRROR_BASEURL='https://mirror.rackspace.com/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://yum.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
fi

###############################################################################
if [[ "$CENTOS_TEN" = '10' ]]; then

    if [ "$(uname -m)" == 'aarch64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi
    fi

    if [ "$(uname -m)" == 'x86_64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    else

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel10-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    fi # centos 10 uname -m

fi

###############################################################################
if [[ "$CENTOS_NINE" = '9' ]]; then

    if [ "$(uname -m)" == 'aarch64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi
    fi

    if [ "$(uname -m)" == 'x86_64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    else

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel9-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    fi # centos 9 uname -m

fi

###############################################################################
if [[ "$CENTOS_EIGHT" = '8' ]]; then

    if [ "$(uname -m)" == 'aarch64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-aarch64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi
    fi

    if [ "$(uname -m)" == 'x86_64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    else

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel8-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    fi # centos 8 uname -m

fi

###############################################################################
if [[ "$CENTOS_SEVEN" = '7' ]]; then

    if [ "$(uname -m)" == 'aarch64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos7-aarch64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos7-aarch64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos7-aarch64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos7-aarch64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos7-aarch64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos7-aarch64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi
    fi

    if [ "$(uname -m)" == 'x86_64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    else

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/rhel7-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    fi # centos 7 uname -m

fi

###############################################################################
if [[ "$CENTOS_SIX" = '6' ]]; then

    if [ "$MARIADB55ARCH" == 'x86_64' ]; then

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-amd64
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
# rpm --import https://yum.mariadb.org/RPM-GPG-KEY-MariaDB
# /etc/yum.repos.d/mariadb.repo
# yum install MariaDB-server MariaDB-client
# http://downloads.mariadb.org/mariadb/repositories/
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    else

if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-x86
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'SG' || "$MDB_CONTINENT" = 'AS' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-x86
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'DE' || "$MDB_CONTINENT" = 'EU' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-x86
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'AU' || "$MDB_CONTINENT" = 'OC' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-x86
module_hotfixes=1
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
elif [[ "$MDB_COUNTRY" = 'CN' ]]; then
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-x86
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
else
cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
# rpm --import https://yum.mariadb.org/RPM-GPG-KEY-MariaDB
# /etc/yum.repos.d/mariadb.repo
# yum install MariaDB-server MariaDB-client
# http://downloads.mariadb.org/mariadb/repositories/
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos6-x86
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
EOF
fi

    fi # arch check
fi # centos6 check

if [[ "$CENTOSVER" > 5 && "$CENTOSVER" < 6 ]]; then

    if [ "$MARIADB55ARCH" == 'x86_64' ]; then

cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
# rpm --import https://yum.mariadb.org/RPM-GPG-KEY-MariaDB
# /etc/yum.repos.d/mariadb.repo
# yum install MariaDB-server MariaDB-client
# http://downloads.mariadb.org/mariadb/repositories/
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos5-amd64
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
priority=8
EOF

    else

cat > "/etc/yum.repos.d/mariadb.repo" <<EOF
# rpm --import https://yum.mariadb.org/RPM-GPG-KEY-MariaDB
# /etc/yum.repos.d/mariadb.repo
# yum install MariaDB-server MariaDB-client
# http://downloads.mariadb.org/mariadb/repositories/
[mariadb]
name = MariaDB
baseurl = ${MDB_MIRROR_BASEURL}/${MDB_REPO_VER}/centos5-x86
gpgkey=${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB
gpgcheck=1
priority=8
EOF

    fi # arch check
fi # centos5 check
###############################################################################

# only run for CentOS 6.x
if [[ "$CENTOS_SIX" = '6' ]]; then
    echo ""
    echo "Check for existing mysql-server packages"
    OLDMYSQLSERVER=`rpm -qa | grep 'mysql-server' | head -n1`
    if [[ ! -z "$OLDMYSQLSERVER" ]]; then
        echo "rpm -e --nodeps $OLDMYSQLSERVER"
        rpm -e --nodeps $OLDMYSQLSERVER
    fi
fi # CENTOS_SEVEN != 7

# only run for CentOS 7.x
if [[ "$CENTOS_SEVEN" = '7' ]]; then
    echo ""
    echo "Check for existing mariadb packages"
    OLDMYSQLSERVER=`rpm -qa | grep 'mariadb-server' | head -n1`
    if [[ ! -z "$OLDMYSQLSERVER" ]]; then
        echo "rpm -e --nodeps $OLDMYSQLSERVER"
        rpm -e --nodeps $OLDMYSQLSERVER
    fi
    echo ""
    echo "Check for existing mariadb-libs package"
    OLDMYSQL_LIBS=`rpm -qa | grep 'mariadb-libs' | head -n1`
    if [[ ! -z "$OLDMYSQL_LIBS" ]]; then
        # echo "rpm -e --nodeps $OLDMYSQL_LIBS"
        # rpm -e --nodeps $OLDMYSQL_LIBS
        echo "yum -y remove mariadb-libs"
        yum -y remove mariadb-libs
    fi
    echo ""
    # Should not exist on CentOS 7 systems
    echo "Check for existing MySQL-shared-compat"
    OLDMYSQL_SHAREDCOMPAT=`rpm -qa | grep 'MySQL-shared-compat' | head -n1`
    if [[ ! -z "$OLDMYSQL_SHAREDCOMPAT" ]]; then
        echo "yum -y remove MySQL-shared-compat"
        yum -y remove MySQL-shared-compat
    fi
fi # CENTOS_SEVEN != 7

# only run for CentOS 10.x
if [[ "$CENTOS_TEN" = '10' ]]; then
    echo ""
    echo "Check for existing mysql8.4 packages"
    OLDMYSQL84_COMMON=`rpm -qa | grep 'mysql8.4-common' | head -n1`
    if [[ ! -z "$OLDMYSQL84_COMMON" ]]; then
        echo "${YUMDNFBIN} -y remove mysql8.4-common mysql8.4-libs perl-DBD-MySQL"
        ${YUMDNFBIN} -y remove mysql8.4-common mysql8.4-libs perl-DBD-MySQL
    fi
fi # CENTOS_TEN = 10

if [[ "$CENTALTREPO_DISABLE" = [nN] ]]; then
    DISABLECENTALTREPO=" --disablerepo=CentALT"
else
    DISABLECENTALTREPO=""
fi # CENTALTREPO_DISABLE

# only run for CentOS 7.x
if [[ "$CENTOS_SEVEN" = '7' ]]; then
    # for CentOS 7.x and excluding default mariadb 
    # opting for mariadb official yum repo instead
    if [[ ! `grep exclude /etc/yum.conf` ]]; then
        cecho "Can't find exclude line in /etc/yum.conf... adding exclude line for mariadb*" $boldgreen
        echo "exclude=mariadb*">> /etc/yum.conf
    fi
fi # CENTOS_SEVEN = 7

###############################################################################
echo ""

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "MariaDB 11.8 Yum Install"
    fi

echo "MariaDB 11.8 YUM install..."

if [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' ]]; then
  yumpriorities_opt=""
  # yumdisable_appstream=' --disablerepo=AppStream'
  yumdisable_appstream=""
else
  yumpriorities_opt=' --disableplugin=priorities'
  yumdisable_appstream=""
fi

if [ -f /etc/yum.repos.d/rpmforge.repo ]; then
    DISABLEOTHERREPO=" --disablerepo=epel --disablerepo=rpmforge${yumpriorities_opt}"
else
    DISABLEOTHERREPO=" --disablerepo=epel${yumpriorities_opt}"
fi

# set /etc/my.cnf templates
setmycnf

sed -i 's/skip-pbxt/#skip-pbxt/g' /etc/my.cnf
sed -i 's/innodb_use_purge_thread = 4/innodb_purge_threads=1/g' /etc/my.cnf
sed -i 's/innodb_extra_rsegments/#innodb_extra_rsegments/g' /etc/my.cnf
sed -i 's/innodb_adaptive_checkpoint/innodb_adaptive_flushing_method/g' /etc/my.cnf
sed -i 's|ignore-db-dir|ignore_db_dirs|g' /etc/my.cnf
# sed -i 's|^innodb_thread_concurrency|#innodb_thread_concurrency|g' /etc/my.cnf
sed -i 's|^skip-federated|#skip-federated|g' /etc/my.cnf
sed -i 's|^skip-pbxt|#skip-pbxt|g' /etc/my.cnf
sed -i 's|^skip-pbxt_statistics|#skip-pbxt_statistics|g' /etc/my.cnf
sed -i 's|^skip-archive|#skip-archive|g' /etc/my.cnf
sed -i 's|^innodb_buffer_pool_dump_at_shutdown|#innodb_buffer_pool_dump_at_shutdown|g' /etc/my.cnf
sed -i 's|^innodb_buffer_pool_load_at_startup|#innodb_buffer_pool_load_at_startup|g' /etc/my.cnf
# deprecated in 10.5
sed -i '/^innodb_thread_concurrency/d' /etc/my.cnf
sed -i '/^innodb_log_files_in_group/d' /etc/my.cnf
sed -i '/^innodb_buffer_pool_instances/d' /etc/my.cnf
sed -i '/^innodb_support_xa/d' /etc/my.cnf
sed -i '/^innodb_file_format/d' /etc/my.cnf
sed -i '/^innodb_large_prefix/d' /etc/my.cnf
# mariadb 10.6 utf8 no longer exists for character set
# https://mariadb.com/kb/en/changes-improvements-in-mariadb-114/
# https://jira.mariadb.org/browse/MDEV-8334
# sed -i '/^character-set-server/d' /etc/my.cnf

# MariaDB 10.6 client package includes mytop
# client already so no longer need EPEL version
yum -y remove mytop
if [[ -f /etc/yum.repos.d/epel.repo && ! "$(grep 'mytop' /etc/yum.repos.d/epel.repo)" ]]; then
  NEW_MYTOP_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/epel.repo) mytop")
  sed -i "s|^exclude=.*|$NEW_MYTOP_EXCLUDES|" /etc/yum.repos.d/epel.repo
fi
if [[ -f /etc/yum.repos.d/rpmforge.repo && ! "$(grep 'mytop' /etc/yum.repos.d/rpmforge.repo)" ]]; then
  NEW_MYTOP_EXCLUDES=$(echo "$(grep '^exclude=' /etc/yum.repos.d/rpmforge.repo) mytop")
  sed -i "s|^exclude=.*|$NEW_MYTOP_EXCLUDES|" /etc/yum.repos.d/rpmforge.repo
fi

# only run for CentOS 6.x
if [[ "$CENTOS_SIX" = '6' ]]; then
    echo ""
    echo "*************************************************"
    cecho "MariaDB 11.8.x YUM install..." $boldgreen
    cecho "yum -q -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}" $boldgreen
    echo "*************************************************"
    echo ""
    time yum -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}

    cp -a /etc/my.cnf /etc/my.cnf-newold
elif [[ "$CENTOS_SEVEN" = '7' ]]; then
    # run for CentOS 7.x
    echo "time ${YUMDNFBIN}${CACHESKIP} -q -y --disableplugin=fastestmirror,downloadonly${DISABLECENTALTREPO}${DISABLEOTHERREPO} install perl-DBI"
    time ${YUMDNFBIN}${CACHESKIP} -q -y --disableplugin=fastestmirror,downloadonly${DISABLECENTALTREPO}${DISABLEOTHERREPO} install perl-DBI

    echo ""
    echo "*************************************************"
    cecho "MariaDB 11.8.x YUM install..." $boldgreen
    cecho "yum -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}" $boldgreen
    echo "*************************************************"
    echo ""
    time time $YUMDNFBIN -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}

    cp -a /etc/my.cnf /etc/my.cnf-newold
elif [[ "$CENTOS_EIGHT" = '8' ]]; then
    # run for CentOS 8.x
    echo "time ${YUMDNFBIN}${CACHESKIP} -q -y install perl-DBI"
    time ${YUMDNFBIN}${CACHESKIP} -q -y install perl-DBI

    echo ""
    echo "*************************************************"
    cecho "MariaDB 11.8.x YUM install..." $boldgreen
    cecho "yum -q -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}${yumdisable_appstream}" $boldgreen
    echo "*************************************************"
    echo ""
    time time $YUMDNFBIN -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}${yumdisable_appstream}

    cp -a /etc/my.cnf /etc/my.cnf-newold
elif [[ "$CENTOS_NINE" = '9' ]]; then
    # run for CentOS 9.x
    echo "time ${YUMDNFBIN}${CACHESKIP} -q -y install perl-DBI"
    time ${YUMDNFBIN}${CACHESKIP} -q -y install perl-DBI

    echo ""
    echo "*************************************************"
    cecho "MariaDB 11.8.x YUM install..." $boldgreen
    cecho "yum -q -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}${yumdisable_appstream}" $boldgreen
    echo "*************************************************"
    echo ""
    time time $YUMDNFBIN -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}${yumdisable_appstream}

    cp -a /etc/my.cnf /etc/my.cnf-newold
elif [[ "$CENTOS_TEN" = '10' ]]; then
    # run for CentOS 10.x
    echo "time ${YUMDNFBIN}${CACHESKIP} -q -y install perl-DBI"
    time ${YUMDNFBIN}${CACHESKIP} -q -y install perl-DBI

    echo ""
    echo "*************************************************"
    cecho "MariaDB 11.8.x YUM install..." $boldgreen
    cecho "yum -q -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}${yumdisable_appstream}" $boldgreen
    echo "*************************************************"
    echo ""
    time time $YUMDNFBIN -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared${DISABLEOTHERREPO}${yumdisable_appstream}

    cp -a /etc/my.cnf /etc/my.cnf-newold
fi # CENTOS_SEVEN != 7

# refresh client command names for the MariaDB version just installed;
# MariaDB 11.4+ RPMs ship only the mariadb-* names
set_mariadb_client_commands

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "/etc/my.cnf compat checks"
    fi

###############################################################################
echo ""

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "MariaDB 11.8 Specific /etc/my.cnf"
    fi

cat >>/etc/my.cnf<<FFF


[mariadb-11.8]
log_slow_query=0
log_slow_query_time=1
log_slow_query_file=/var/lib/mysql/slowq.log

#innodb_file_format = Barracuda
innodb_default_row_format = dynamic
innodb_file_per_table = 1

# performance regressions
# https://jira.mariadb.org/browse/MDEV-16337
# https://jira.mariadb.org/browse/MDEV-20697
#join_cache_level=0
optimizer_use_condition_selectivity=1

## wsrep specific
# wsrep_on=OFF
# wsrep_provider
# wsrep_cluster_address
# binlog_format=ROW
# default_storage_engine=InnoDB
# innodb_autoinc_lock_mode=2
# innodb_doublewrite=1
# query_cache_size=0

# 2 variables needed to switch from XtraDB to InnoDB plugins
#plugin-load=ha_innodb
#ignore_builtin_innodb

## MariaDB 10 only save and restore buffer pool pages
## warm up InnoDB buffer pool on server restarts
innodb_buffer_pool_dump_at_shutdown=1
innodb_buffer_pool_load_at_startup=1
## Disabled settings
performance_schema=OFF
innodb_stats_on_metadata=OFF
innodb_sort_buffer_size=2M
innodb_online_alter_log_max_size=128M
query_cache_strip_comments=0
log_slow_filter =admin,filesort,filesort_on_disk,full_join,full_scan,query_cache,query_cache_miss,tmp_table,tmp_table_on_disk

# page compression
# 10.1+ https://mariadb.com/kb/en/mariadb/compression/
#innodb_compression_algorithm=zlib
#innodb_use_fallocate=0
#innodb_use_mtflush=0
#innodb_mtflush_threads=4
FFF

# changed variables for 10.11.1
# https://jira.mariadb.org/browse/MDEV-7567
sed -i '/^min_examined_row_limit/d' /etc/my.cnf
sed -i '/^slow_query_log/d' /etc/my.cnf
sed -i '/^slow_query_log_file/d' /etc/my.cnf
sed -i '/^long_query_time/d' /etc/my.cnf

echo ""

mysqltmpdir

echo "setup /var/log/mysqld.log"
touch /var/log/mysqld.log
chown mysql:mysql /var/log/mysqld.log
chmod 600 /var/log/mysqld.log
ls -lah /var/log/mysqld.log
echo

# only run for CentOS 6.x
if [[ "$CENTOS_SIX" = '6' ]]; then
    mysqlinitfix
fi # CENTOS_SEVEN != 7

if [[ "$CENTOS_TEN" = '10' || "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' || "$CENTOS_SEVEN" = '7' ]] && [[ ! -f /etc/systemd/system/mariadb.service.d/openfileslimit.conf && -d /etc/systemd/system/mariadb.service.d/ ]]; then
    echo "Initial Install: Update MariaDB 10 setting for LimitNOFILE=524288"
cat > "/etc/systemd/system/mariadb.service.d/openfileslimit.conf" <<TDG
[Service]
LimitNOFILE=524288
TDG
  systemctl daemon-reload
fi

if [[ "$CENTOS_TEN" = '10' || "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' || "$CENTOS_SEVEN" = '7' ]] && [[ ! -f /etc/systemd/system/mariadb.service.d/notifyaccess.conf && -d /etc/systemd/system/mariadb.service.d/ ]]; then
    echo "Initial Install: Update MariaDB 10 setting for NotifyAccess=all"
cat > "/etc/systemd/system/mariadb.service.d/notifyaccess.conf" <<TDG
[Service]
NotifyAccess=all
TDG
  systemctl daemon-reload
fi

if [[ "$CENTOS_TEN" = '10' || "$CENTOS_NINE" = '9' || "$CENTOS_EIGHT" = '8' || "$CENTOS_SEVEN" = '7' ]] && [[ ! -f /etc/systemd/system/mariadb.service.d/oomscoreadjust.conf && -d /etc/systemd/system/mariadb.service.d/ ]]; then
    echo "Initial Install: Update MariaDB 10 setting for OOMScoreAdjust=-1000"
cat > "/etc/systemd/system/mariadb.service.d/oomscoreadjust.conf" <<TDG
[Service]
OOMScoreAdjust=-1000
TDG
  systemctl daemon-reload
fi

cmservice mysql restart

echo
systemctl show mariadb --no-pager | grep -E 'LimitNOFILE|NotifyAccess|OOM'
echo

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "MariaDB 10 Plugins"
    fi

    echo "------------------------------------------------"
    echo "Installing MariaDB 10 plugins"
    echo "------------------------------------------------"
    echo "${ALIAS_MYSQL} -e \"INSTALL SONAME 'metadata_lock_info';\""
    ${ALIAS_MYSQL} -e "INSTALL SONAME 'metadata_lock_info';"
    echo "${ALIAS_MYSQL} -e \"INSTALL SONAME 'query_cache_info';\""
    ${ALIAS_MYSQL} -e "INSTALL SONAME 'query_cache_info';"
    echo "${ALIAS_MYSQL} -e \"INSTALL SONAME 'query_response_time';\""
    ${ALIAS_MYSQL} -e "INSTALL SONAME 'query_response_time';"
    # echo "------------------------------------------------"
    # echo "Installing MariaDB 10 XtraDB Engine plugin"
    # echo "------------------------------------------------"
    # echo "${ALIAS_MYSQL} -e \"INSTALL SONAME 'ha_xtradb';\""
    # ${ALIAS_MYSQL} -e "INSTALL SONAME 'ha_xtradb';"
    echo "${ALIAS_MYSQL} -t -e \"SELECT * FROM mysql.plugin;\""
    ${ALIAS_MYSQL} -t -e "SELECT * FROM mysql.plugin;"
    echo "${ALIAS_MYSQL} -t -e \"SHOW PLUGINS;\""
    ${ALIAS_MYSQL} -t -e "SHOW PLUGINS;"
    echo "${ALIAS_MYSQL} -t -e \"SHOW ENGINES;\""
    ${ALIAS_MYSQL} -t -e "SHOW ENGINES;"

    if [ "$UNATTENDED" == 'nn' ]; then
echo ""
echo "------------------------------------------------"
echo "Updating MySQL database tables"
echo "------------------------------------------------"
read -ep "Do you have a MySQL root password set ? [y/n]: " mysqlrootset
echo ""

if [[ "$mysqlrootset" == [yY] ]]; then
    echo "Enter MySQL root password when prompted"
    echo "${ALIAS_MYSQL_UPGRADE} -u root -p"
    ${ALIAS_MYSQL_UPGRADE} -u root -p

    echo "------------------------------------------------"
    echo "Installing MariaDB 10 plugins"
    echo "------------------------------------------------"
    echo "${ALIAS_MYSQL} -u root -p -e \"INSTALL SONAME 'metadata_lock_info';\""
    ${ALIAS_MYSQL} -u root -p -e "INSTALL SONAME 'metadata_lock_info';"
    echo "${ALIAS_MYSQL} -u root -p -e \"INSTALL SONAME 'query_cache_info';\""
    ${ALIAS_MYSQL} -u root -p -e "INSTALL SONAME 'query_cache_info';"
    echo "${ALIAS_MYSQL} -u root -p -e \"INSTALL SONAME 'query_response_time';\""
    ${ALIAS_MYSQL} -u root -p -e "INSTALL SONAME 'query_response_time';"
    # echo "------------------------------------------------"
    # echo "Installing MariaDB 10 XtraDB Engine plugin"
    # echo "------------------------------------------------"
    # echo "${ALIAS_MYSQL} -u root -p -e \"INSTALL SONAME 'ha_xtradb';\""
    # ${ALIAS_MYSQL} -u root -p -e "INSTALL SONAME 'ha_xtradb';"

    echo "${ALIAS_MYSQL} -u root -p -e \"SELECT * FROM mysql.plugin;\""
    ${ALIAS_MYSQL} -u root -p -e "SELECT * FROM mysql.plugin;"
    echo "${ALIAS_MYSQL} -u root -p -e \"SHOW PLUGINS;\""
    ${ALIAS_MYSQL} -u root -p -e "SHOW PLUGINS;"
    echo "${ALIAS_MYSQL} -u root -p -e \"SHOW ENGINES;\""
    ${ALIAS_MYSQL} -u root -p -e "SHOW ENGINES;"
else
    echo "${ALIAS_MYSQL_UPGRADE}"
    ${ALIAS_MYSQL_UPGRADE}

    echo "------------------------------------------------"
    echo "Installing MariaDB 10 plugins"
    echo "------------------------------------------------"
    echo "${ALIAS_MYSQL} -e \"INSTALL SONAME 'metadata_lock_info';\""
    ${ALIAS_MYSQL} -e "INSTALL SONAME 'metadata_lock_info';"
    echo "${ALIAS_MYSQL} -e \"INSTALL SONAME 'query_cache_info';\""
    ${ALIAS_MYSQL} -e "INSTALL SONAME 'query_cache_info';"
    echo "${ALIAS_MYSQL} -e \"INSTALL SONAME 'query_response_time';\""
    ${ALIAS_MYSQL} -e "INSTALL SONAME 'query_response_time';"
    # echo "------------------------------------------------"
    # echo "Installing MariaDB 10 XtraDB Engine plugin"
    # echo "------------------------------------------------"
    # echo "${ALIAS_MYSQL} -e \"INSTALL SONAME 'ha_xtradb';\""
    # ${ALIAS_MYSQL} -e "INSTALL SONAME 'ha_xtradb';"
    echo "${ALIAS_MYSQL} -t -e \"SELECT * FROM mysql.plugin;\""
    ${ALIAS_MYSQL} -t -e "SELECT * FROM mysql.plugin;"
    echo "${ALIAS_MYSQL} -t -e \"SHOW PLUGINS;\""
    ${ALIAS_MYSQL} -t -e "SHOW PLUGINS;"
    echo "${ALIAS_MYSQL} -t -e \"SHOW ENGINES;\""
    ${ALIAS_MYSQL} -t -e "SHOW ENGINES;"

fi
    fi #unattended
echo ""

perdbiinstall
perldbiexclude
# reinstall postfix removed from mariadb-libs removale
if [[ $(rpm -q postfix >/dev/null 2>&1; echo $?) != '0' ]]; then
    time $YUMDNFBIN -y install postfix${DISABLEOTHERREPO} 
fi
if [[ $(rpm -q net-snmp >/dev/null 2>&1; echo $?) != '0' ]]; then
    time $YUMDNFBIN -y install net-snmp${DISABLEOTHERREPO} 
fi
mytop_setup

if [[ "$CENTALTREPO_DISABLE" = [nN] ]]; then
# make sure MariaDB 5.5 is updated from only one repo
echo ""
if [[ -z "$(grep 'exclude=mariadb' /etc/yum.repos.d/centalt.repo)" ]]; then
echo "exclude=mariadb*" >> /etc/yum.repos.d/centalt.repo
fi
fi # CENTALTREPO_DISABLE

# exclude MariaDB Galera Server
if [[ -z "$(grep 'exclude=MariaDB-Galera-server' /etc/yum.repos.d/mariadb.repo)" ]]; then
echo "exclude=MariaDB-Galera-server" >> /etc/yum.repos.d/mariadb.repo
fi

set_mariadb_mysqldump_charset

# setup mariadb mysql log rotation
funct_logmysqlrotate

}

mariadbeleveneight_installfunct() {

MDB_DEBUG='n'

if [[ "$MDB_INSTALL" = [yY] ]]; then
mysql_memory_backup || exit 1
    echo "*************************************************"
    cecho "* Installing MariaDB " $boldgreen
    echo "*************************************************"

cmservice mysql stop

${YUMDNFBIN}${CACHESKIP} -y remove mysql mysql-libs

if [ ! -d /home/mysqltmp ]; then
mkdir /home/mysqltmp
chmod 1777 /home/mysqltmp
CHOWNMYSQL=y
fi

#echo -e "\nCopying MariaDB my-mdb.cnf file to /etc/my.cnf\n"
#    cp $CUR_DIR/config/mysql/my-mdb.cnf /etc/my.cnf

    # The MariaDB mirror uses x86 and amd64 prefixes for rpm folders instead of i386/x84_64, so compensate for that...
    if [ ${ARCH} == 'x86_64' ];
    then
        MDB_ARCH='amd64'
    else
        MDB_ARCH='x86'
        ARCH='i386'
    fi

    cd $DIR_TMP

if [[ "$MDB_DEBUG" = [yY] ]]; then
exit
fi

perdbiinstall
perldbiexclude

cmservice mysql stop

#yum -y remove mysql mysql-libs

rpm -e --nodeps $(rpm -qa mysql-libs) >/dev/null 2>&1

echo

#read -ep "Does this server have less than <=2048MB of memory installed ? [y/n]: " lessmem

#echo
#echo

setmycnf

#download mariadb rpms

echo "rpm -Uvh MariaDB-shared-${MDB_VERSION}.el5.${ARCH}.rpm"
    rpm -Uvh MariaDB-shared-${MDB_VERSION}.el5.${ARCH}.rpm
echo "rpm -Uvh MariaDB-client-${MDB_VERSION}.el5.${ARCH}.rpm"
    rpm -Uvh MariaDB-client-${MDB_VERSION}.el5.${ARCH}.rpm
echo "rpm -Uvh MariaDB-devel-${MDB_VERSION}.el5.${ARCH}.rpm"
    rpm -Uvh MariaDB-devel-${MDB_VERSION}.el5.${ARCH}.rpm

#killall mysqld_safe
#killall mysqld
# gzip /var/lib/mysql/{ibdata1,ib_logfile0,ib_logfile1}

echo "rpm -Uvh MariaDB-server-${MDB_VERSION}.el5.${ARCH}.rpm"
    rpm -Uvh MariaDB-server-${MDB_VERSION}.el5.${ARCH}.rpm

# check MariaDB server installed properly
cmservice mysql status

ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    echo ""
    echo "MariaDB-server-${MDB_VERSION}.el5.${ARCH}.rpm not installed properly"
    exit
    echo ""
    fi

cecho "Ensure mysql system directory has correct permissions" $boldgreen
cecho " chown -R mysql:mysql /var/lib/mysql/mysql/" $boldgreen
chown -R mysql:mysql /var/lib/mysql/mysql/

#echo "rpm -Uvh MariaDB-test-${MDB_VERSION}.el5.${ARCH}.rpm"
    #rpm -Uvh MariaDB-test-${MDB_VERSION}.el5.${ARCH}.rpm

    yum ${CACHESKIP} -y install perl-DBD-MySQL
    yum ${CACHESKIP} -q clean all

#download mysqltuner mysqlreport

    cd $DIR_TMP

   # chkconfig --levels 235 mysql on
   # cmservice mysql restart

if [[ ! `grep exclude /etc/yum.conf` ]]; then

cecho "Can't find exclude line in /etc/yum.conf... adding exclude line for mysql*" $boldgreen

echo "exclude=mysql*">> /etc/yum.conf

else

cecho "exclude line exists... adding exclude line for mysql*" $boldgreen

yum_exclude_add 'mysql*'

fi

    echo "*************************************************"
    cecho "* Starting MariaDB Server Installation" $boldgreen
    echo "*************************************************"

${ALIAS_MYSQL_UPGRADE} --force --verbose

mysqlproclimit

cmservice mysql restart
#mysql_secure_installation
    
    echo "*************************************************"
    cecho "* MariaDB installed" $boldgreen
    echo "*************************************************"
    
    /etc/init.d/mysql stop
    /etc/init.d/mysql start
fi

if [[ "$MDB_YUMREPOINSTALL" = [yY] && "$MDB_INSTALL" = [nN] ]]; then

    echo "*************************************************"
    cecho "* Installing MariaDB via CentOS Yum Repo " $boldgreen
    echo "*************************************************"

#yum -y remove mysql mysql-libs
# Preserve the original before RPM operations; setmycnf stages its replacement.
mysql_memory_backup || exit 1

mariadb118_yuminstall

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "New Initial /etc/my.cnf"
    fi

echo "new initial /etc/my.cnf"
echo "================================================="
cat /etc/my.cnf
echo "================================================="
echo

# if [[ "$lessmem" = [yY] ]]; then
#     echo $lessmem
#     echo -e "\nCopying MariaDB my-mdb10-min.cnf file to /etc/my.cnf\n"
#     cp $CUR_DIR/config/mysql/my-mdb10-min.cnf /etc/my.cnf
# else
#     echo $lessmem
#     echo -e "\nCopying MariaDB my-mdb10.cnf file to /etc/my.cnf\n"
#     cp $CUR_DIR/config/mysql/my-mdb10.cnf /etc/my.cnf
# fi

if [[ ! `grep exclude /etc/yum.conf` ]]; then
    cecho "Can't find exclude line in /etc/yum.conf... adding exclude line for mysql*" $boldgreen
    echo "exclude=mysql*">> /etc/yum.conf
else
    cecho "exclude line exists... adding exclude line for mysql*" $boldgreen
    yum_exclude_add 'mysql*'
fi

    echo "*************************************************"
    cecho "* Starting MariaDB Secure Installation" $boldgreen
    echo "*************************************************"

echo "setup /var/log/mysqld.log"
touch /var/log/mysqld.log
chown mysql:mysql /var/log/mysqld.log
chmod 600 /var/log/mysqld.log
ls -lah /var/log/mysqld.log
echo

${ALIAS_MYSQL_UPGRADE} --force --verbose
mjemalloc
cmservice mysql restart
#mysql_secure_installation

if [[ "$CENTOS_SIX" = '6' ]]; then
    # for CentOS 5.x and 6.x only
    # remove default innodb tablespace and log files that are incompatible with
    # MariaDB 5.5 / 10 included my.cnf used
    # not necessary for CentOS 7.x though
    cmservice mysql stop
    gzip /var/lib/mysql/{ib_logfile0,ib_logfile1}
    cmservice mysql start
elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
    # ensure MariaDB starts up initially
    echo
fi

# https://community.centminmod.com/posts/25691/
if [ -f /usr/local/src/centminmod/tools/setio.sh ]; then
    /usr/local/src/centminmod/tools/setio.sh set
fi  
    echo "*************************************************"
    cecho "* MariaDB installed" $boldgreen
    echo "*************************************************"
    
    if [[ "$CENTOS_SIX" = '6' ]]; then
        echo
        echo "After MariaDB installation"
        date
        cmservice mysql stop
        cmservice mysql start
        chkconfig mysql on
        chkconfig mariadb on
    elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        echo "After MariaDB installation"
        date
        systemctl stop mariadb
        systemctl start mariadb
        systemctl enable mariadb
    fi
fi

}