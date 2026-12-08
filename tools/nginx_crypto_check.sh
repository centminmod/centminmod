#!/bin/bash

version_to_number() {
    echo "$@" | awk -F. '{ printf("%d%03d%03d%03d\n", $1,$2,$3,$4); }'
}

get_latest_aws_lc_version() {
    local latest_version
    latest_version=$(curl -s "https://api.github.com/repos/aws/aws-lc/tags?page=1&per_page=500" | jq -r '.[].name' | grep -E -iv 'alpha|beta|rc|fips' | head -n1)
    if [[ -n "$latest_version" ]]; then
        echo "${latest_version#v}"
    else
        echo "1.30.1"  # Fallback version
    fi
}

get_latest_openssl_version() {
    local branch=$1
    local latest_version
    latest_version=$(curl -s "https://api.github.com/repos/openssl/openssl/tags?page=1&per_page=500" | jq -r '.[].name' | grep -E -iv 'alpha|beta|rc|fips' | grep "^openssl-${branch//./\\.}\." | head -n1)
    if [[ -n "$latest_version" ]]; then
        echo "${latest_version#openssl-}"
    else
        case $branch in
            3.3) echo "3.3.1" ;;  # Fallback versions
            3.2) echo "3.2.2" ;;
            3.1) echo "3.1.5" ;;
            3.0) echo "3.0.14" ;;
            1.1.1) echo "1.1.1w" ;;
            *) echo "unknown" ;;
        esac
    fi
}

get_latest_libressl_version() {
    local branch=$1
    local latest_version
    latest_version=$(curl -s "https://api.github.com/repos/libressl/portable/tags?page=1&per_page=500" | jq -r '.[].name' | grep -E -iv 'alpha|beta|rc|fips' | grep "^v${branch//./\\.}\." | head -n1)
    if [[ -n "$latest_version" ]]; then
        echo "${latest_version#v}"
    else
        case $branch in
            4.4) echo "4.4.1" ;;  # Fallback versions
            4.3) echo "4.3.3" ;;
            3.9) echo "3.9.2" ;;
            3.8) echo "3.8.4" ;;
            *) echo "unknown" ;;
        esac
    fi
}

check_nginx_crypto() {
    local nginx_v_output="$1"
    
    if [[ $nginx_v_output =~ "built with OpenSSL" ]]; then
        if [[ $nginx_v_output =~ "AWS-LC" ]]; then
            NGINX_CRYPTO_LIBRARY_USED="AWS-LC"
            NGINX_CRYPTO_LIBRARY_VERSION=$(echo "$nginx_v_output" | grep -oP 'AWS-LC \K[0-9.]+' | head -n1)
            local latest_version=$(get_latest_aws_lc_version)
            if [[ "$NGINX_CRYPTO_LIBRARY_VERSION" == "$latest_version" ]]; then
                NGINX_CRYPTO_LIBRARY_VERSION+=" (up to date)"
            else
                NGINX_CRYPTO_LIBRARY_VERSION+=" (update available $latest_version)"
            fi
        elif [[ $nginx_v_output =~ "BoringSSL" ]]; then
            NGINX_CRYPTO_LIBRARY_USED="BoringSSL"
            NGINX_CRYPTO_LIBRARY_VERSION="N/A"
        elif [[ $nginx_v_output =~ OpenSSL\ [0-9.]+[a-z]?\+quic ]]; then
            NGINX_CRYPTO_LIBRARY_USED="quicTLS"
            NGINX_CRYPTO_LIBRARY_VERSION=$(echo "$nginx_v_output" | grep -oP 'OpenSSL \K[0-9.]+w?\+quic' | head -n1)
        elif [[ $nginx_v_output =~ "FIPS" ]]; then
            if [[ $nginx_v_output =~ "running with OpenSSL" ]]; then
                NGINX_CRYPTO_LIBRARY_USED="System-OpenSSL-FIPS"
            else
                NGINX_CRYPTO_LIBRARY_USED="OpenSSL-FIPS"
            fi
            NGINX_CRYPTO_LIBRARY_VERSION=$(echo "$nginx_v_output" | grep -oP 'OpenSSL \K[0-9.]+[a-z]?(?=.*FIPS)' | head -n1)
            NGINX_CRYPTO_LIBRARY_VERSION+=" (system FIPS version)"
        elif [[ $nginx_v_output =~ "built with OpenSSL" ]]; then
            NGINX_CRYPTO_LIBRARY_USED="OpenSSL"
            NGINX_CRYPTO_LIBRARY_VERSION=$(echo "$nginx_v_output" | grep -oP 'OpenSSL \K[0-9.]+' | head -n1)
            local current_major=$(echo $NGINX_CRYPTO_LIBRARY_VERSION | cut -d. -f1)
            local current_minor=$(echo $NGINX_CRYPTO_LIBRARY_VERSION | cut -d. -f2)
            local current_branch="$current_major.$current_minor"
            local latest_version=$(get_latest_openssl_version $current_branch)
            if [[ "$NGINX_CRYPTO_LIBRARY_VERSION" == "$latest_version" ]]; then
                NGINX_CRYPTO_LIBRARY_VERSION+=" (up to date)"
            elif [[ "$latest_version" != "unknown" ]]; then
                NGINX_CRYPTO_LIBRARY_VERSION+=" (update available $latest_version)"
            fi
        else
            NGINX_CRYPTO_LIBRARY_USED="Unknown"
            NGINX_CRYPTO_LIBRARY_VERSION="Unknown"
        fi
    elif [[ $nginx_v_output =~ "built with LibreSSL" ]]; then
        NGINX_CRYPTO_LIBRARY_USED="LibreSSL"
        NGINX_CRYPTO_LIBRARY_VERSION=$(echo "$nginx_v_output" | grep -oP 'LibreSSL \K[0-9.]+' | head -n1)
        local current_branch=$(echo $NGINX_CRYPTO_LIBRARY_VERSION | cut -d. -f1-2)
        local latest_version=$(get_latest_libressl_version $current_branch)
        if [[ "$NGINX_CRYPTO_LIBRARY_VERSION" == "$latest_version" ]]; then
            NGINX_CRYPTO_LIBRARY_VERSION+=" (up to date)"
        # a fallback version older than the one built never shows as an update
        elif [[ "$latest_version" != "unknown" ]] && (( $(version_to_number $NGINX_CRYPTO_LIBRARY_VERSION) < $(version_to_number $latest_version) )); then
            NGINX_CRYPTO_LIBRARY_VERSION+=" (update available $latest_version)"
        fi
    else
        NGINX_CRYPTO_LIBRARY_USED="Unknown"
        NGINX_CRYPTO_LIBRARY_VERSION="Unknown"
    fi

    # Convert version to numeric format for internal use
    if [[ $NGINX_CRYPTO_LIBRARY_VERSION != "N/A" && $NGINX_CRYPTO_LIBRARY_VERSION != "Unknown" ]]; then
        NGINX_CRYPTO_LIBRARY_VERSION_NUMBER=$(version_to_number ${NGINX_CRYPTO_LIBRARY_VERSION%% *})
    else
        NGINX_CRYPTO_LIBRARY_VERSION_NUMBER=0
    fi
    echo "Nginx Crypto Library: $NGINX_CRYPTO_LIBRARY_USED $NGINX_CRYPTO_LIBRARY_VERSION"
}

# nginx_crypto_check.sh pq: local, read-only report for post-quantum (ML-KEM)
# key exchange; see guides/cloudflare-post-quantum-origin.md. It loads the
# NGINX_PQ_GROUPS helpers from inc/nginx_configure.inc, so it reads the config
# the same way menu 4 does.
pq_report() {
    local conf=/usr/local/nginx/conf/nginx.conf inc v ssl fips el scan state anchors recs rc reason note=''
    inc="$(dirname "$(readlink -f "$0")")/../inc/nginx_configure.inc"
    if [[ ! -f "$inc" ]] || ! source <(sed -n '/^# NGINX_PQ_GROUPS helpers: begin/,/^# NGINX_PQ_GROUPS helpers: end/p' "$inc") \
        || ! declare -F nginx_pq_groups_records >/dev/null; then
        echo "cannot load the NGINX_PQ_GROUPS helpers from $inc"
        return 1
    fi
    v=$(/usr/local/sbin/nginx -V 2>&1)
    ssl=$(printf '%s\n' "$v" | sed -n 's/^built with //p' | head -n1)
    echo "nginx TLS library: ${ssl:-unknown}"
    if printf '%s\n' "$v" | grep -q -- '--with-openssl='; then
        echo "  built from source (--with-openssl=)"
    fi
    if command -v update-crypto-policies >/dev/null 2>&1; then
        echo "system crypto policy: $(update-crypto-policies --show 2>/dev/null || echo unknown)"
    fi
    if fips=$(cat /proc/sys/crypto/fips_enabled 2>/dev/null); then
        [[ "$fips" = 1 ]] && echo "FIPS mode: on" || echo "FIPS mode: off"
    fi
    printf 'NGINX_PQ_GROUPS line (# centminmod-pq-groups) in %s: ' "$conf"
    if [[ -f "$conf" ]] && scan=$(nginx_pq_groups_awk scan "$conf") && read -r state anchors <<< "$scan"; then
        case "$state" in
            none) echo "none" ;;
            managed) echo "present, unedited" ;;
            duplicate) echo "present more than once (menu 4 removes them)" ;;
            optout) echo "commented out (left off)" ;;
            *) echo "edited or moved (menu 4 leaves it alone)" ;;
        esac
    else
        echo "cannot read $conf"
    fi
    el=$(. /etc/os-release 2>/dev/null; echo "${VERSION_ID%%.*}")
    if [[ "$el" = 9 ]]; then
        reason=$(NGINX_PQ_GROUPS=y CENTOS_NINE=9 nginx_pq_groups_unmet)
        echo "EL9 NGINX_PQ_GROUPS='y' conditions: ${reason:-all met}"
    elif [[ "$el" = 10 ]]; then
        echo "EL10 post-quantum key exchange for HTTPS: $(nginx_pq_groups_el10_status)"
    fi
    echo "ssl_ecdh_curve and ssl_conf_command settings:"
    recs=$(nginx_pq_groups_records)
    rc=$?
    if [[ "$rc" = 1 ]]; then
        note=' (nginx -T failed: scan of /usr/local/nginx/conf, may include files nginx does not load)'
        echo "  nginx -T failed, so this is a scan of the files under /usr/local/nginx/conf:"
    elif [[ "$rc" = 2 ]]; then
        echo "  could not scan the nginx config"
    fi
    printf '%s\n' "$recs" | awk -F '\t' '
        $3 == "ecdh" { print "  " $1 ":" $2 ": ssl_ecdh_curve " $4; n++ }
        $3 == "conf" { print "  " $1 ":" $2 ": ssl_conf_command " $4; n++ }
        END { if (!n) print "  none: nginx uses '\''ssl_ecdh_curve auto'\'' (the system policy or library default)" }'
    nginx_pq_groups_warn "$recs" "$note"
}

check_version() {
    case $NGINX_CRYPTO_LIBRARY_USED in
        "OpenSSL")
            local current_major=$(echo $NGINX_CRYPTO_LIBRARY_VERSION | cut -d. -f1)
            local current_minor=$(echo $NGINX_CRYPTO_LIBRARY_VERSION | cut -d. -f2)
            local current_branch

            if (( current_major == 1 )); then
                current_branch="1.1.1"
                echo "Consider upgrading Nginx's crypto library to OpenSSL 3.x or alternative library"
                echo "https://community.centminmod.com/threads/25488/"
            elif (( current_major == 3 || current_major == 4 )); then
                current_branch="$current_major.$current_minor"
            else
                echo "Unknown OpenSSL major version. Please check for updates manually."
                return
            fi

            local latest_version=$(get_latest_openssl_version $current_branch)
            if [[ "$latest_version" == "unknown" ]]; then
                echo "Unable to determine the latest version for OpenSSL $current_branch"
                echo "https://community.centminmod.com/threads/25488/"
            elif (( $(version_to_number $NGINX_CRYPTO_LIBRARY_VERSION) < $(version_to_number $latest_version) )); then
                echo "A newer version of Nginx's OpenSSL $current_branch is available: $latest_version"
                echo "https://community.centminmod.com/threads/25488/"
            fi
            ;;
        "OpenSSL-FIPS"|"System-OpenSSL-FIPS")
            # echo "This is a OpenSSL FIPS system version. Updates are managed by the YUM."
            return
            ;;
        "LibreSSL")
            local current_branch=$(echo $NGINX_CRYPTO_LIBRARY_VERSION | cut -d. -f1-2)

            local latest_version=$(get_latest_libressl_version $current_branch)
            if [[ "$latest_version" == "unknown" ]]; then
                echo "Unable to determine the latest version for LibreSSL $current_branch"
            elif (( $(version_to_number $NGINX_CRYPTO_LIBRARY_VERSION) < $(version_to_number $latest_version) )); then
                echo "A newer version of LibreSSL $current_branch is available: $latest_version"
                echo "https://community.centminmod.com/threads/25488/"
            fi

            # Check if there's a newer minor version available
            if [[ "$current_branch" = '3.8' ]]; then
                local latest_39=$(get_latest_libressl_version "3.9")
                echo "Consider upgrading to LibreSSL 3.9.x. Latest 3.9.x version: $latest_39"
                echo "https://community.centminmod.com/threads/25488/"
            fi
            ;;
        "AWS-LC")
            local latest_version=$(get_latest_aws_lc_version)
            if (( $(version_to_number $NGINX_CRYPTO_LIBRARY_VERSION) < $(version_to_number $latest_version) )); then
                echo "A newer version of AWS-LC is available: $latest_version"
                echo "https://community.centminmod.com/threads/25488/"
            fi
            ;;
    esac
}

if [[ "$1" = pq ]]; then
    pq_report
    exit
fi

# Get Nginx version info
nginx_version_info=$(nginx -V 2>&1)

# Check crypto library
check_nginx_crypto "$nginx_version_info"

# Check if a newer version is available
check_version

# Optional: Print full Nginx version info for reference
# echo "---"
# echo "Full Nginx version info:"
# echo "$nginx_version_info"
