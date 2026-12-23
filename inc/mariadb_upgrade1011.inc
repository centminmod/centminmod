backupmsg1011() {

echo ""
cat <<EOF
-------------------------------------------------------------------------------
 This upgrades MariaDB 10.6.x to MariaDB 10.11.x. Test it on a test server first.
 On a live server, or if MySQL databases already exist, back them up before
 running this upgrade script via mysqldump - instructions at: 
 http://dev.mysql.com/doc/refman/5.6/en/mysqldump.html.

 ###################################################################
 ###          IMPORTANT MYSQLDUMP BACKUP BEFORE UPGRADE          ###
 ###        OR RISK DATA LOSS DUE TO MARIADB 10.11 Changes        ###
 ###################################################################

 For each DATABASENAME backup via mysqldump i.e.

  mysqldump --opt --routines DATABASENAME > /path/to/DATABASENAME_backup.sql
EOF
sleep 5

echo "------------------------------------------------------------------------"
echo ""
read -ep "Have you backed up your databases ? [y/n] " askbackup

if [[ "$askbackup" != [yY] ]]; then
echo ""
cecho "Aborting MariaDB 10.11.x upgrade..." $boldyellow
exit
fi

echo ""
echo "MariaDB 10.11.x https://mariadb.com/kb/en/changes-improvements-in-mariadb-1011/"
echo 
echo "!!  Note  !!"
echo "upgrade process can take more >5 minutes.. you may want to shutdown"
echo "nginx server to not show mysql errors to visitors on your site or" 
echo "put site(s) into maintenance mode before proceeding with mysql upgrade"
sleep 15
echo
read -ep "Do you want to continue with upgrade to MariaDB 10.11.x ? [y/n] " contbackup

if [[ "$contbackup" != [yY] ]]; then
echo ""
cecho "Aborting MariaDB 10.11.x upgrade..." $boldyellow
exit
fi

    # if you set /etc/centminmod/custom_config.inc file to
    # MARIADB_UPDATEMAINTENANCE=y
    # then whenever you run mariadb upgrade, you put all sites
    # on server into 503 maintenance mode first and once
    # updated, disable 503 maintenance mod after
    if [[ "$MARIADB_UPDATEMAINTENANCE" = [yY] ]]; then
        if [ -f /usr/bin/sitestatus ]; then
            /usr/bin/sitestatus off
        fi
    fi

echo
echo "checking mysql root password works in /root/.my.cnf"
sleep 5
echo "mysqladmin ver"
# Check if mysqladmin command exists before running password check
if ! command -v mysqladmin >/dev/null 2>&1; then
    echo
    echo "mysqladmin command not found - MariaDB-server may not be installed"
    echo "Skipping password check, will attempt installation..."
    CHECK_MYSQLPASS='0'
else
    mysqladmin ver
    CHECK_MYSQLPASS=$?
fi

if [[ "$CHECK_MYSQLPASS" != '0' ]]; then
    echo
    echo "mysql root user password in /root/.my.cnf is not correct"
    if [ ! -f /root/.my.cnf ]; then
        echo "or"
        echo "/root/.my.cnf file doesn't exist"
    fi
    cecho "Aborting MariaDB 10.11.x upgrade..." $boldyellow
    mariadb1011_sites_on
    exit
fi

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Preparing Shutdown For Upgrade"
    fi

# full purge and change buffer merge before shutting down to ensure data files are in sync 
# prior to upgrade
if [[ "$SKIP_INNODBFASTSHUTDOWNDISABLE" = [nN] ]]; then
    echo
    ${ALIAS_MYSQL} -e "set global innodb_fast_shutdown=0;"
    echo "continuing upgrade in ~300 seconds..."
    echo "..."
    sleep 20
    echo "..... continue in 300s"
    sleep 20
    echo "....... continue in 280s"
    sleep 20
    echo "......... continue in 260s"
    sleep 20
    echo "........... continue in 240s"
    sleep 20
    echo "............. continue in 220s"
    sleep 20
    echo "............... continue in 200s"
    sleep 20
    echo "................. continue in 180s"
    sleep 20
    echo ".................. continue in 160s"
    sleep 20
    echo ".................... continue in 140s"
    sleep 20
    echo "...................... continue in 120s"
    sleep 20
    echo "........................ continue in 80s"
    sleep 20
    echo ".......................... continue in 60s"
    sleep 20
    echo "............................ continue in 40s"
    sleep 20
    echo ".............................. continue in 20s"
    sleep 20
fi
}

# Pre-flight repository validation function
# Tests if MariaDB repository is accessible before removing existing packages
validate_mariadb_repo() {
    local repo_url="${1:-https://mirror.mariadb.org/yum}"
    local repo_version="${2:-10.11}"
    local os_arch="${3:-rhel7-amd64}"
    
    # Detect distribution from /etc/os-release
    local distro_name="centos"
    if [ -f /etc/os-release ]; then
        if grep -qi "almalinux" /etc/os-release; then
            distro_name="almalinux"
        elif grep -qi "rocky" /etc/os-release; then
            distro_name="rockylinux"
        fi
    fi
    
    echo
    echo "*************************************************"
    cecho "Pre-flight MariaDB Repository Validation" $boldgreen
    echo "*************************************************"
    echo "Testing repository accessibility before upgrade..."
    echo "Distribution: $distro_name"
    echo
    
    # Test repomd.xml accessibility
    local test_url="${repo_url}/${repo_version}/${os_arch}/repodata/repomd.xml"
    echo "Testing: $test_url"
    
    # Try to download repomd.xml
    curl -sL --connect-timeout 10 --max-time 30 "$test_url" -o /tmp/mariadb_repomd_test.xml 2>/dev/null
    local curl_exit_code=$?
    
    if [[ "$curl_exit_code" -ne 0 ]]; then
        echo
        cecho "ERROR: Cannot access MariaDB repository at $test_url" $boldred
        cecho "Repository validation failed with curl exit code: $curl_exit_code" $boldred
        rm -f /tmp/mariadb_repomd_test.xml
        return 1
    fi
    
    # Validate XML format
    if command -v xmllint >/dev/null 2>&1; then
        xmllint --format /tmp/mariadb_repomd_test.xml >/dev/null 2>&1
        local xml_exit_code=$?
        
        if [[ "$xml_exit_code" -ne 0 ]]; then
            echo
            cecho "ERROR: Invalid repository metadata XML from $test_url" $boldred
            cecho "Repository appears corrupted or inaccessible" $boldred
            rm -f /tmp/mariadb_repomd_test.xml
            return 1
        fi
    fi
    
    # Create temporary repo configuration for package query test
    local temp_repo="/tmp/mariadb_test_$$.repo"
    cat > "$temp_repo" <<EOF
[mariadb-test]
name = MariaDB Test Repo
baseurl = ${repo_url}/${repo_version}/${os_arch}
gpgcheck=0
enabled=1
EOF
    
    # Add module_hotfixes for EL8+ systems to allow MariaDB packages to override module streams
    if [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
        echo "module_hotfixes=1" >> "$temp_repo"
    fi
    
    echo "Testing package availability..."
    # Test if we can query packages from the repository
    yum -q --disablerepo="*" --enablerepo="mariadb-test" -c "$temp_repo" list available MariaDB-server 2>/dev/null
    local yum_exit_code=$?
    
    # Clean up
    rm -f "$temp_repo" /tmp/mariadb_repomd_test.xml
    
    if [[ "$yum_exit_code" -ne 0 ]]; then
        echo
        cecho "WARNING: Cannot query packages from MariaDB repository" $boldyellow
        cecho "Repository URL: ${repo_url}/${repo_version}/${os_arch}" $boldyellow
        echo
        echo "Possible causes:"
        echo "1. Repository is deprecated or moved"
        echo "2. Network connectivity issues"
        echo "3. Geographic mirror is down"
        echo
        
        # Don't attempt fallback if already testing the mirror repository
        if [[ "$repo_url" != "https://mirror.mariadb.org/yum" ]]; then
            echo "Attempting fallback to mirror repository..."
            validate_mariadb_repo "https://mirror.mariadb.org/yum" "$repo_version" "$os_arch"
            return $?
        else
            cecho "ERROR: Repository validation failed. Cannot proceed with upgrade." $boldred
            echo
            echo "Manual intervention required:"
            echo "1. Check network connectivity"
            echo "2. Verify repository URL is correct"
            echo "3. Consider using a different mirror"
            echo
            cecho "Aborting MariaDB upgrade to prevent system damage." $boldred
            return 1
        fi
    fi
    
    echo
    cecho "Repository validation successful!" $boldgreen
    echo "Repository is accessible and packages are available."
    echo
    return 0
}

mysqlinitfix() {

if [[ -z "$(grep 'user_beancounters' /etc/init.d/mysql)" ]]; then
sed -i 's/#!\/bin\/sh/#!\/bin\/sh\nif [ -f \/proc\/user_beancounters ]; then\nulimit -s 512\nfi\n/g' /etc/init.d/mysql
fi

}

mariadb105uninstall() {
OLDMARIADBVERS=`rpm -qa | grep MariaDB`

echo "#####################################################"

# List current existing MariaDB versions for RPMs
echo "Current MariaDB versions installed:"
for mrpm in $OLDMARIADBVERS
do
echo $mrpm
done

echo "#####################################################"

# Determine OS architecture for repository validation
local os_arch=""
if [[ "$CENTOS_NINE" = '9' && "$(uname -m)" == 'aarch64' ]]; then
    os_arch="centos9-aarch64"
elif [[ "$CENTOS_NINE" = '9' && "$(uname -m)" == 'x86_64' ]]; then
    os_arch="rhel9-amd64"
elif [[ "$CENTOS_EIGHT" = '8' && "$(uname -m)" == 'aarch64' ]]; then
    os_arch="centos8-aarch64"
elif [[ "$CENTOS_EIGHT" = '8' && "$(uname -m)" == 'x86_64' ]]; then
    os_arch="rhel8-amd64"
elif [[ "$CENTOS_SEVEN" = '7' && "$(uname -m)" == 'aarch64' ]]; then
    os_arch="centos7-aarch64"
elif [[ "$CENTOS_SEVEN" = '7' && "$(uname -m)" == 'x86_64' ]]; then
    os_arch="rhel7-amd64"
else
    # Default fallback
    os_arch="rhel7-amd64"
fi

# Pre-flight validation: Test repository before removing packages
# MariaDB 10.11 uses mirror.mariadb.org with distribution-specific paths
if ! validate_mariadb_repo "https://mirror.mariadb.org/yum" "10.11" "$os_arch"; then
    echo
    cecho "ERROR: MariaDB repository validation failed!" $boldred
    cecho "Cannot proceed with package removal until repository is accessible." $boldred
    echo
    echo "The upgrade has been safely aborted. Your existing MariaDB installation remains intact."
    echo
    # Restore fast shutdown if it was disabled
    if [[ "$SKIP_INNODBFASTSHUTDOWNDISABLE" = [nN] ]]; then
        ${ALIAS_MYSQL} -e "set global innodb_fast_shutdown=1;" 2>/dev/null
    fi
    exit 1
fi

echo "Proceeding to remove existing MariaDB versions:"
echo "please wait while processing...."

OLDMARIADBSHARED=`rpm -qa | grep MariaDB | awk '/MariaDB-shared/'`
OLDMARIADBCLIENT=`rpm -qa | grep MariaDB | awk '/MariaDB-client/'`
OLDMARIADBDEVEL=`rpm -qa | grep MariaDB | awk '/MariaDB-devel/'`
OLDMARIADBSERVER=`rpm -qa | grep MariaDB | awk '/MariaDB-server/'`
OLDMARIADBTEST=`rpm -qa | grep MariaDB | awk '/MariaDB-test/'`
OLDMARIADBCOMMON=`rpm -qa | grep MariaDB | awk '/MariaDB-common/'`
OLDMARIADBCOMPAT=`rpm -qa | grep MariaDB | awk '/MariaDB-compat/'`
OLDGALERA=`rpm -qa | grep galera | awk '/galera/'`

# Temporarily remove perl-DBD-MySQL exclusion to allow upgrade operations
if [[ -f "${SCRIPT_DIR}/inc/perl_mysql_utils.inc" ]]; then
    source "${SCRIPT_DIR}/inc/perl_mysql_utils.inc"
    manage_perl_dbd_mysql_exclude remove
fi

yum -q -y remove perl-DBD-MySQL

echo "rpm -e $OLDMARIADBTEST"
echo "rpm -e $OLDMARIADBSERVER"
echo "rpm -e $OLDMARIADBCLIENT"
echo "rpm -e $OLDMARIADBDEVEL"
echo "rpm -e $OLDGALERA"
echo "rpm -e --nodeps $OLDMARIADBSHARED"
echo "rpm -e --nodeps $OLDMARIADBCOMPAT"
echo "rpm -e --nodeps $OLDMARIADBCOMMON"

rpm -e $OLDMARIADBTEST
rpm -e $OLDMARIADBSERVER
rpm -e $OLDMARIADBCLIENT
rpm -e $OLDMARIADBDEVEL
rpm -e $OLDGALERA
rpm -e --nodeps $OLDMARIADBSHARED
rpm -e --nodeps $OLDMARIADBCOMPAT
rpm -e --nodeps $OLDMARIADBCOMMON

yum clean all

if [ -z "$OLDMARIADBVERS" ]; then
echo "MariaDB old versions successfully removed..."
fi

echo "#####################################################"

}

mariadb1011install() {
    # MariaDB 10.11 LTS uses mirror.mariadb.org
    # These variables must be set here since mariadb106uninstall() is skipped
    # Fix added 2025-12-30: Variables were moved into mariadb106uninstall() but
    # that function remains commented out, causing empty repo URLs
    MDB_MIRROR_BASEURL='https://mirror.mariadb.org/yum'
    MDB_ARCHIVES_PUBKEY='https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY'

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "MariaDB 10.11.x Repo Setup"
    fi

    echo "*************************************************"
    cecho "MariaDB 10.11.x Repo setup..." $boldgreen
   echo "*************************************************"
echo ""

yum clean all

CENTOSVER=`cat /etc/redhat-release | awk '{ print $3 }'`

if [ "$CENTOSVER" == 'release' ]; then
    CENTOSVER=$(awk '{ print $4 }' /etc/redhat-release | cut -d . -f1,2)
    if [[ "$(cat /etc/redhat-release | awk '{ print $4 }' | cut -d . -f1)" = '7' ]]; then
        CENTOS_SEVEN='7'
    elif [[ "$(cat /etc/redhat-release | awk '{ print $4 }' | cut -d . -f1)" = '8' ]]; then
        CENTOS_EIGHT='8'
    elif [[ "$(cat /etc/redhat-release | awk '{ print $4 }' | cut -d . -f1)" = '9' ]]; then
        CENTOS_NINE='9'
    elif [[ "$(cat /etc/redhat-release | awk '{ print $4 }' | cut -d . -f1)" = '10' ]]; then
        CENTOS_TEN='10'
    fi
fi

if [ "$CENTOSVER" == 'Enterprise' ]; then
CENTOSVER=`cat /etc/redhat-release | awk '{ print $7 }'`
fi

MARIADB55ARCH=`uname -m`

#MDB_COUNTRY=$(curl -${ipv_forceopt}s https://ipinfo.io/geo 2>&1 | sed -e 's|[{}]||' -e 's/\(^"\|"\)//g' -e 's|,||' | awk '/country: / {print $2}')
MDB_TOTALMEM=$(($(awk '/MemTotal/ {print $2}' /proc/meminfo)/1024))
MDB_VIRTWHAT_GET=$(virt-what)
MDB_VIRTWHAT="${MDB_VIRTWHAT_GET:-d}"
MDB_DTIME=$(tail -1 /root/centminlogs/centminmod_downloadtimes_*.log)
MDB_DTIME_SEC=$(echo "$MDB_DTIME" |awk '{printf("%.2f\n",$7)}')
MDB_NTIME=$(tail -1 /root/centminlogs/centminmod_ngxinstalltime_*.log)
MDB_NTIME_SEC=$(echo "$MDB_NTIME" |awk '{printf("%.2f\n",$7)}')
if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
    MDB_GEOIP=$(curl -${ipv_forceopt}s -A "$CURL_AGENT $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED 10.11 upgrade D:$MDB_DTIME_SEC N:$MDB_NTIME_SEC $MDB_VIRTWHAT $MDB_CITY $MDB_COLO" https://geoip.centminmod.com/v3 | jq -r)
elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
    MDB_GEOIP=$(curl -${ipv_forceopt}s -A "$CURL_AGENT $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED 10.11 upgrade D:$MDB_DTIME_SEC N:$MDB_NTIME_SEC $MDB_VIRTWHAT $MDB_CITY $MDB_COLO" https://geoip.centminmod.com/v4 | jq -r)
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
echo

MDB_REPO_VER=10.11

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

# Repository key imports handled after validation passes
# Mirror selection moved to mariadb106uninstall() for pre-validation
if [[ "$MDB_COUNTRY" = 'US' || "$MDB_CONTINENT" = 'NA' ]]; then
    MDB_MIRROR_BASEURL='https://mirror.rackspace.com/mariadb/yum'
    MDB_REPOMD_URL="${MDB_MIRROR_BASEURL}/${MDB_REPO_DIR}/repodata/repomd.xml"
    # fallback check of repomd.xml
    curl -s "$MDB_REPOMD_URL" -o repomd.xml
    MDB_REPOMD_URL_CHECK=$(xmllint --format repomd.xml >/dev/null 2>&1 ; echo $?)
    rm -f repomd.xml
    if [[ "$MDB_REPOMD_URL_CHECK" -ne '0' ]]; then
        MDB_MIRROR_BASEURL='https://rpm.mariadb.org'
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
        MDB_MIRROR_BASEURL='https://rpm.mariadb.org'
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
        MDB_MIRROR_BASEURL='https://rpm.mariadb.org'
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
        MDB_MIRROR_BASEURL='https://rpm.mariadb.org'
    fi
    echo "rpm --import ${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    rpm --import "${MDB_MIRROR_BASEURL}/RPM-GPG-KEY-MariaDB"
    # https://mariadb.com/kb/en/gpg/#rpm-source-key-pre-2023
    echo "rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY"
    rpm --import https://supplychain.mariadb.com/MariaDB-Server-GPG-KEY
elif [[ "$MDB_COUNTRY" = 'RU' ]]; then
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
        MDB_MIRROR_BASEURL='https://rpm.mariadb.org'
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
        MDB_MIRROR_BASEURL='https://rpm.mariadb.org'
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
        MDB_MIRROR_BASEURL='https://rpm.mariadb.org'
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
        MDB_MIRROR_BASEURL='https://rpm.mariadb.org'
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

}

# MariaDB 10.11 post-install steps
# Called after yum install completes - handles my.cnf, mysql_upgrade, plugins, systemd, etc.
# Extracted 2025-12-30: Allows reuse by auto-recovery function without code duplication
mariadb1011_postinstall() {
\cp -af /etc/my.cnf /etc/my.cnf-newold-mariadb10-2
echo ""
    echo "*************************************************"
    cecho "* Adjust old MariaDB 10.x /etc/my.cnf " $boldyellow
    cecho "  for MariaDB 10.11.x my.cnf compatibility " $boldyellow
    echo "*************************************************"

# unalias cp
if [ -f /etc/my.cnf.rpmorig ]; then
\cp -f /etc/my.cnf.rpmsave /etc/my.cnf
fi

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "MariaDB 10.11.x /etc/my.cnf Adjustments"
    fi

cat >>/etc/my.cnf<<FFF


[mariadb-10.11]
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

# Defragmenting unused space on InnoDB tablespace
innodb_defragment=1
innodb_defragment_n_pages=7
innodb_defragment_stats_accuracy=0
innodb_defragment_fill_factor_n_recs=20
innodb_defragment_fill_factor=0.9
innodb_defragment_frequency=40

# page compression
# 10.1+ https://mariadb.com/kb/en/mariadb/compression/
#innodb_compression_algorithm=zlib
#innodb_use_fallocate=0
#innodb_use_mtflush=0
#innodb_mtflush_threads=4
FFF

# sed -i 's/skip-pbxt/#skip-pbxt/g' /etc/my.cnf
# sed -i 's/innodb_use_purge_thread = 4/innodb_purge_threads=1/g' /etc/my.cnf
# sed -i 's/innodb_extra_rsegments/#innodb_extra_rsegments/g' /etc/my.cnf
# sed -i 's/innodb_adaptive_checkpoint/innodb_adaptive_flushing_method/g' /etc/my.cnf
# sed -i 's/innodb_additional_mem_pool_size/#innodb_additional_mem_pool_size/g' /etc/my.cnf
# sed -i 's/skip-innodb/innodb=ON/g' /etc/my.cnf
sed -i 's|ignore-db-dir|ignore_db_dirs|g' /etc/my.cnf
# sed -i 's|^innodb_thread_concurrency|#innodb_thread_concurrency|g' /etc/my.cnf
sed -i 's|^skip-federated|#skip-federated|g' /etc/my.cnf
sed -i 's|^skip-pbxt|#skip-pbxt|g' /etc/my.cnf
sed -i 's|^skip-pbxt_statistics|#skip-pbxt_statistics|g' /etc/my.cnf
sed -i 's|^skip-archive|#skip-archive|g' /etc/my.cnf
sed -i 's|^innodb_buffer_pool_dump_at_shutdown|#innodb_buffer_pool_dump_at_shutdown|g' /etc/my.cnf
sed -i 's|^innodb_buffer_pool_load_at_startup|#innodb_buffer_pool_load_at_startup|g' /etc/my.cnf
# deprecated in 10.6
sed -i '/^innodb_thread_concurrency/d' /etc/my.cnf
sed -i '/^innodb_log_files_in_group/d' /etc/my.cnf
sed -i '/^innodb_buffer_pool_instances/d' /etc/my.cnf
sed -i '/^innodb_support_xa/d' /etc/my.cnf
sed -i '/^innodb_file_format/d' /etc/my.cnf
sed -i '/^innodb_large_prefix/d' /etc/my.cnf
# mariadb 10.6 utf8 no longer exists for character set
# https://mariadb.com/kb/en/changes-improvements-in-mariadb-106/
# https://jira.mariadb.org/browse/MDEV-8334
# sed -i '/^character-set-server/d' /etc/my.cnf

# changed variables for 10.11.1
# https://jira.mariadb.org/browse/MDEV-7567
sed -i '/^min_examined_row_limit/d' /etc/my.cnf
sed -i '/^slow_query_log/d' /etc/my.cnf
sed -i '/^slow_query_log_file/d' /etc/my.cnf
sed -i '/^long_query_time/d' /etc/my.cnf

echo ""

cmservice mysql start
sleep 15
cmservice mysql restart

if [[ "$(echo $?)" != '0' ]]; then
    echo
    echo "## !! mysql failed to start properly !! ##"
    echo "journalctl -xn"
    journalctl -xn
    echo
    # MariaDB logs to the systemd journal unless log-error is set in /etc/my.cnf
    mdb_errlog=$(sed -n 's|^log[-_]error[[:space:]]*=[[:space:]]*||p' /etc/my.cnf | tail -1)
    if [ -f "$mdb_errlog" ]; then
        echo "tail -50 $mdb_errlog"
        mdb_startlog=$(tail -50 "$mdb_errlog")
    else
        echo "journalctl -u mariadb -n 50"
        mdb_startlog=$(journalctl -u mariadb -n 50 --no-pager -o cat)
    fi
    echo "$mdb_startlog"
    echo
    echo "possible errors / warnings"
    echo "$mdb_startlog" | grep -E -v 'Dumping|dump' | grep -E --color '\[ERROR\]|\[Warning\]'
    echo
    echo "possible unknown or incompatible /etc/my.cnf set options below"
    echo "maybe need to comment out or remove these in /etc/my.cnf"
    # [ERROR] /usr/sbin/mariadbd: unknown option '--name' or unknown variable 'name=value'
    UNKNOWNOPT=$(echo "$mdb_startlog" | sed -nE "s/.*\[ERROR\].* unknown (option|variable) '(--)?([A-Za-z0-9_-]+).*/\3/p" | sort -u)
    for u in $UNKNOWNOPT; do
        echo "$u"
    done
    echo
    echo "attempting auto commenting out of invalid options"
    \cp -af /etc/my.cnf /etc/my.cnf-b4autocommenting
    for u in $UNKNOWNOPT; do
        echo "auto comment out $u in /etc/my.cnf"
        sed -i -E "s~^[[:space:]]*${u}[[:space:]]*([=#].*)?\$~#&~" /etc/my.cnf
    done
    cmservice mysql restart
fi
echo
ls -lAhrt /var/lib/mysql/

sleep 3

if [ ! -f /root/.my.cnf ]; then
    echo ""
    echo "------------------------------------------------"
    echo "Updating MySQL database tables"
    echo "------------------------------------------------"
    read -p "Do you have a MySQL root password set ? [y/n]: " mysqlrootset
    echo ""
else
    mysqlrootset=n
fi

if [[ "$mysqlrootset" == [yY] ]]; then
    echo "Enter MySQL root password when prompted"
    echo "or hit enter to continue"
    echo "mysql_upgrade -u root -p --verbose"
    mysql_upgrade -u root -p --verbose || mdb_upgrade_failed=1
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

    # echo "Enter MySQL root password when prompted"
    # echo "or hit enter to continue"
    # echo "mysql_upgrade -u root -p --force"
    # mysql_upgrade -u root -p --force

    # sed -i 's/innodb=ON/innodb=OFF/g' /etc/my.cnf
else
    echo "mysql_upgrade --verbose"
    mysql_upgrade --verbose || mdb_upgrade_failed=1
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

 #    echo "mysql_upgrade --force"
    # mysql_upgrade --force

    # sed -i 's/innodb=ON/innodb=OFF/g' /etc/my.cnf
fi

#   echo "------------------------------------------------"
#   echo "Enabling MariaDB 10 XtraDB Engine plugin"
#   echo "------------------------------------------------"
# sed -i 's/#plugin-load=ha_xtradb/plugin-load=ha_xtradb/g' /etc/my.cnf
# sed -i 's/#ignore_builtin_innodb/ignore_builtin_innodb/g' /etc/my.cnf
# sed -i 's/innodb_purge_threads=1/#innodb_purge_threads=1/g' /etc/my.cnf

# sed -i 's/innodb_doublewrite = 1/#innodb_doublewrite = 1/g' /etc/my.cnf
# sed -i 's/innodb_doublewrite=1/#innodb_doublewrite=1/g' /etc/my.cnf

set_mariadb_mysqldump_charset

# mariadb 10.1 systemd changes https://community.centminmod.com/posts/22696/
if [[ "$CENTOS_SEVEN" = '7' ]] ; then
    if [ -f /etc/systemd/system/mariadb.service.d/migrated-from-my.cnf-settings.conf ]; then
        rm -rf /etc/systemd/system/mariadb.service.d/migrated-from-my.cnf-settings.conf
cat > "/etc/systemd/system/mariadb.service.d/mdb101.conf" <<EFF
[Service]
OOMScoreAdjust=-600
LimitNOFILE=524288
LimitNPROC=16384
Nice=-5
EFF
    systemctl daemon-reload
    fi
fi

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

mysqltmpdir

cmservice mysql restart
remove_anonymous_mysqlusers

echo
systemctl show mariadb --no-pager | grep -E 'LimitNOFILE|NotifyAccess|OOM'
echo
if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' ]] ; then
    cmchkconfig mariadb on
else
    cmchkconfig mysql on
fi

sed -i 's|^#innodb_buffer_pool_dump_at_shutdown|innodb_buffer_pool_dump_at_shutdown|g' /etc/my.cnf
sed -i 's|^#innodb_buffer_pool_load_at_startup|innodb_buffer_pool_load_at_startup|g' /etc/my.cnf

echo ""

perdbiinstall

# Re-establish perl-DBD-MySQL exclusion after upgrade
if [[ -f "${SCRIPT_DIR}/inc/perl_mysql_utils.inc" ]]; then
    source "${SCRIPT_DIR}/inc/perl_mysql_utils.inc"
    manage_perl_dbd_mysql_exclude add
fi

echo ""

mysqladmin ver

echo

    mariadb1011_sites_on
}

# MARIADB_UPDATEMAINTENANCE='y': take the sites out of 503 maintenance mode at the end
# of the upgrade and wherever it stops early, but only when MariaDB is running
mariadb1011_sites_on() {
    [[ "$MARIADB_UPDATEMAINTENANCE" = [yY] && -f /usr/bin/sitestatus ]] || return 0
    if systemctl is-active --quiet mariadb; then
        /usr/bin/sitestatus on
    else
        echo "Your sites are still in 503 maintenance mode. Once MariaDB runs again: /usr/bin/sitestatus on"
    fi
}

# the upgrade changes two InnoDB shutdown settings: put them back when it stops while
# MariaDB 10.6 still runs
mariadb1011_restore_shutdown_opts() {
    if [[ -n "$mdb_shutdown_opts" ]] && systemctl is-active --quiet mariadb; then
        ${ALIAS_MYSQL} -e "$mdb_shutdown_opts"
    fi
}

# mariadb1011_repo_ok <YUM repo url>: succeeds when its whole repomd.xml downloads
mariadb1011_repo_ok() {
    local repomd
    repomd=$(curl "-${ipv_forceopt}fsSL" --connect-timeout 15 --max-time 60 "$1/repodata/repomd.xml") && [[ "$repomd" = *'</repomd>'* ]]
}

# mariadb1011install picks a mirror by country. If that one can't be reached, use the
# mirror which passed mariadb1011_precheck
mariadb1011_repo_fallback() {
    local repofile=/etc/yum.repos.d/mariadb.repo url
    url=$(sed -n 's/^baseurl *= *//p' "$repofile" | head -1)
    if [[ -n "$mdb1011_mirror" ]] && ! mariadb1011_repo_ok "$url"; then
        echo "MariaDB 10.11 YUM repo $url can't be reached, using $mdb1011_mirror"
        sed -i "s|${MDB_MIRROR_BASEURL}/|${mdb1011_mirror}/|g" "$repofile"
        rpm --import "${mdb1011_mirror}/RPM-GPG-KEY-MariaDB"
    fi
}

# Stop before MariaDB 10.6 is shut down and removed if no MariaDB 10.11 YUM repo can
# be reached. mariadb1011install only sets the repo up after the removal.
mariadb1011_precheck() {
    local repodir mirror url
    if [[ "$CENTOS_TEN" = '10' ]]; then
        repodir='rhel10-amd64'
    elif [[ "$CENTOS_NINE" = '9' ]]; then
        repodir='rhel9-amd64'
    elif [[ "$CENTOS_EIGHT" = '8' ]]; then
        repodir='rhel8-amd64'
    else
        repodir='rhel7-amd64'
    fi
    echo
    for mirror in https://mirror.rackspace.com/mariadb/yum https://mirror.mariadb.org/yum; do
        url="${mirror}/10.11/${repodir}"
        echo "checking MariaDB 10.11 YUM repo: $url"
        if mariadb1011_repo_ok "$url"; then
            mdb1011_mirror="$mirror"
            return 0
        fi
    done
    echo
    cecho "Error: the MariaDB 10.11 YUM repo can't be reached. Upgrade stopped." $boldred
    echo "MariaDB 10.6 was not changed. Try again later."
    return 1
}

# Post-install steps and checks for the upgrade and for the automatic recovery
# mariadb1011_finish <Upgrade|Recovery>
mariadb1011_finish() {
mdb_upgrade_failed=
if ! rpm -q --qf '%{VERSION}\n' MariaDB-server 2>/dev/null | grep -q '^10\.11\.'; then
    echo
    cecho "Error: MariaDB-server 10.11 was not installed. See the yum messages above." $boldred
    echo "The databases in ${MYSQLDATADIR:-/var/lib/mysql} were not removed. Fix the yum problem, then run:"
    echo "  yum -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared --disablerepo=epel"
    echo "  systemctl enable mariadb; systemctl start mariadb && mysql_upgrade"
    mariadb1011_sites_on
    return 1
fi

mariadb1011_postinstall

# remove mysqlreload cmd shortcut
rm -rf /usr/bin/mysqlreload

if ! systemctl is-active --quiet mariadb; then
    echo
    cecho "Error: MariaDB 10.11 is installed but is not running." $boldred
    echo "check: journalctl -u mariadb and /var/log/mysqld.log"
    return 1
fi
if [[ -n "$mdb_upgrade_failed" ]]; then
    echo
    cecho "Error: MariaDB 10.11 is running, but mysql_upgrade failed. See its messages above." $boldred
    echo "Fix the cause (for example a wrong root password), then run: mysql_upgrade -u root -p"
    return 1
fi

echo "------------------------------------------------"
echo "MariaDB 10.11.x $1 completed"
echo "------------------------------------------------"

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "MariaDB 10.11.x Upgraded"
    fi
}

mariadbtensixtotenelevenupgrade() {
    # Auto-recovery detection for broken state from previous failed upgrade
    # Added 2025-12-30: Detects broken repo with /yum/ prefix (missing https://)
    # and MariaDB-server not installed, offers automatic recovery
    local repo_file="/etc/yum.repos.d/mariadb.repo"
    local broken_state=0

    # Detection criteria: broken baseurl starts with /yum/ instead of https://
    if [[ -f "$repo_file" ]]; then
        local baseurl_line=$(grep "^baseurl" "$repo_file" 2>/dev/null | head -1)
        if [[ "$baseurl_line" =~ ^baseurl[[:space:]]*=[[:space:]]*/yum/ ]]; then
            broken_state=1
        fi
    fi

    # Only trigger recovery if repo is broken AND MariaDB-server is NOT installed
    if [[ "$broken_state" -eq 1 ]] && ! rpm -qa | grep -q "MariaDB-server"; then
        echo
        cecho "*************************************************" $boldred
        cecho "DETECTED: Previous MariaDB upgrade failed!" $boldred
        cecho "MariaDB-server is NOT installed but broken repo exists" $boldred
        cecho "*************************************************" $boldred
        echo
        echo "Current mariadb.repo contents:"
        cat "$repo_file"
        echo

        read -ep "Attempt automatic recovery to MariaDB 10.11? [y/n] " fix_broken

        if [[ "$fix_broken" == [yY] ]]; then
            echo
            cecho "Starting automatic recovery..." $boldgreen

            # Re-run install function (now has variables set at start)
            mariadb1011install

            # exclude MariaDB Galera Server
            if [[ -z "$(grep 'exclude=MariaDB-Galera-server' /etc/yum.repos.d/mariadb.repo)" ]]; then
                echo "exclude=MariaDB-Galera-server" >> /etc/yum.repos.d/mariadb.repo
            fi

            # Restore ib_logfile backups if they exist
            local datadir=$(grep "^datadir" /etc/my.cnf 2>/dev/null | awk -F= '{print $2}' | tr -d ' ')
            datadir="${datadir:-/var/lib/mysql}"
            if [[ -f "${datadir}/ib_logfile0.bak" && ! -f "${datadir}/ib_logfile0" ]]; then
                echo "Restoring InnoDB log files from backup..."
                mv "${datadir}/ib_logfile0.bak" "${datadir}/ib_logfile0"
                mv "${datadir}/ib_logfile1.bak" "${datadir}/ib_logfile1"
            fi

            # Install packages
            echo "*************************************************"
            cecho "MariaDB 10.11.x YUM install (recovery)..." $boldgreen
            echo "*************************************************"
            time yum -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared --disablerepo=epel --disableplugin=priorities

            mariadb1011_finish Recovery
            return $?
        else
            cecho "Aborting. Please manually fix the repository configuration." $boldyellow
            exit 1
        fi
    fi

    # Normal upgrade flow continues below
if [ -z "$OLDMARIADBVERS" ]; then
# Get MYSQLDATADIR with fallback if mysqladmin not available
if command -v ${ALIAS_MYSQLADMIN} >/dev/null 2>&1 && systemctl is-active mariadb >/dev/null 2>&1; then
    MYSQLDATADIR=$(${ALIAS_MYSQLADMIN} var | grep 'datadir' | awk '{ print $4}')
else
    # Fallback: parse from my.cnf or use default
    if [[ -f /etc/my.cnf ]] && grep -q '^datadir' /etc/my.cnf; then
        MYSQLDATADIR=$(grep '^datadir' /etc/my.cnf | awk -F'=' '{print $2}' | tr -d ' ')
    else
        MYSQLDATADIR='/var/lib/mysql'
    fi
    # Validate the datadir exists and looks like a MySQL data directory
    if [[ ! -d "$MYSQLDATADIR" ]]; then
        echo "Warning: Data directory $MYSQLDATADIR does not exist"
        MYSQLDATADIR='/var/lib/mysql'
    fi
    # Check for presence of mysql system database or ibdata file as validation
    if [[ -d "$MYSQLDATADIR" ]] && [[ ! -d "$MYSQLDATADIR/mysql" ]] && [[ ! -f "$MYSQLDATADIR/ibdata1" ]]; then
        echo "Warning: $MYSQLDATADIR does not appear to be a valid MySQL data directory"
    fi
fi

mariadb1011_precheck || return 1

mdb_shutdown_opts=$(${ALIAS_MYSQL} -Nse "select concat('set global innodb_fast_shutdown=', @@global.innodb_fast_shutdown, ', global innodb_buffer_pool_dump_at_shutdown=', @@global.innodb_buffer_pool_dump_at_shutdown)" 2>/dev/null)
backupmsg1011
#mariadb105uninstall

mariadb_upgrade_check_versionlock

# shutdown existing mysql server only if MariaDB is running
if systemctl is-active mariadb >/dev/null 2>&1; then
    echo
    echo "shut down existing MariaDB server for upgrade.."
    ${ALIAS_MYSQL} -e "set global innodb_buffer_pool_dump_at_shutdown=0;"
    sleep 10

    echo
    ${ALIAS_MYSQL} -e "set global innodb_fast_shutdown=0;"
    # Monitor InnoDB status until all operations are complete
    innodb_wait=0
    while true; do
        if check_innodb_status; then
            echo "InnoDB has completed all operations."
            break
        else
            echo "Waiting for InnoDB to complete operations..."
        fi
        sleep 5  # Wait for 5 seconds before checking again
        innodb_wait=$((innodb_wait + 1))
        if [[ "$innodb_wait" -ge 120 ]]; then
            echo
            cecho "Error: InnoDB did not become idle within 10 minutes. Upgrade stopped." $boldred
            echo "MariaDB 10.6 was not removed. Check: ${ALIAS_MYSQL} -e 'SHOW ENGINE INNODB STATUS\G'"
            mariadb1011_restore_shutdown_opts
            mariadb1011_sites_on
            return 1
        fi
    done

    # Issue the shutdown command
    echo "mysqladmin shutdown"
    mysqladmin shutdown

    echo "waiting 60 seconds"
    sleep 60
    # a full InnoDB purge can take longer than that on a large server
    for _ in {1..120}; do
        [[ "$(systemctl is-active mariadb 2>/dev/null)" =~ ^(inactive|failed|unknown)$ ]] && break
        sleep 5
    done
    echo
else
    echo
    echo "MariaDB server not running, skipping shutdown..."
    echo
fi
# MariaDB 10.11 can't start on data files from a 10.6 server that did not shut down
# cleanly, so only go on when the service is stopped, did not fail and no server
# started outside the service still answers
mdb_state=$(systemctl is-active mariadb 2>/dev/null)
if [[ "$mdb_state" != 'inactive' && "$mdb_state" != 'unknown' ]] || ${ALIAS_MYSQLADMIN} ping >/dev/null 2>&1; then
    echo
    cecho "Error: MariaDB 10.6 did not shut down cleanly or still runs outside its service (service state: ${mdb_state:-no reply}). Upgrade stopped." $boldred
    echo "No MariaDB package was removed. Check: systemctl status mariadb"
    echo "If it is stopped, start it before you run this upgrade again: systemctl start mariadb"
    mariadb1011_restore_shutdown_opts
    mariadb1011_sites_on
    return 1
fi
# move aside existing ib_logfile* files
cd $MYSQLDATADIR
ls -lah $MYSQLDATADIR
# rm -rf ib_logfile0.gz ib_logfile1.gz
# mv ib_logfile0 ib_logfile0.bak
# mv ib_logfile1 ib_logfile1.bak
echo

#if [[ "$CENTOS_TEN" -eq '10' && "$(rpm -qa | grep mariadb | awk '/mariadb-server-utils/')" ]]; then
#    remove_mariadb_ten_eleven_native_module
if [[ "$CENTOS_EIGHT" -eq '8' && "$(rpm -qa | grep mariadb | awk '/mariadb-server-utils/')" ]]; then
    remove_mariadb_ten_three_native_module
else
    OLDMARIADBSERVER=`rpm -qa | grep MariaDB | awk '/MariaDB-server/'`
    OLDGALERA=`rpm -qa | grep galera | awk '/galera/'`
    rpm -e $OLDMARIADBSERVER
    rpm -e $OLDGALERA
fi

# MariaDB 10.11 client package includes mytop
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

mariadb1011install
mariadb1011_repo_fallback

if [[ "1$CENTALTREPO_DISABLE" = [nN] ]]; then
    DISABLECENTALTREPO=" --disablerepo=CentALT"
else
    DISABLECENTALTREPO=""
fi # CENTALTREPO_DISABLE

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

if [ -f /etc/my.cnf ]; then
cp /etc/my.cnf /etc/my.cnf-original_before_mariadb1011upgrade
fi

echo ""
    echo "*************************************************"
cecho "MariaDB 10.11.x check available packages" $boldgreen
cecho "yum -q list MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared --disablerepo=epel --disableplugin=priorities" $boldgreen
    echo "*************************************************"
echo ""
time yum -q list MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared --disablerepo=epel --disableplugin=priorities

    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "MariaDB 10.11.x Install"
    fi

echo ""
    echo "*************************************************"
cecho "MariaDB 10.11.x YUM install..." $boldgreen
cecho "yum -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared --disablerepo=epel --disableplugin=priorities" $boldgreen
    echo "*************************************************"
echo ""
time yum -y install MariaDB-client MariaDB-common MariaDB-devel MariaDB-server MariaDB-shared --disablerepo=epel --disableplugin=priorities

mariadb1011_finish Upgrade

fi
}