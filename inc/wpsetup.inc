. "${SCRIPT_DIR}/inc/site_install.inc"

wp_php_config_backends() {
  # Inspect complete directives, including inline blocks, without matching tuning.
  # ponytail: extra includes are unverifiable; expand them only if needed later.
  perl - "$1" "$2" <<'WP_PHP_BACKENDS'
use strict;
use warnings;
my ($path, $mode) = @ARGV;
open my $fh, '<', $path or die "Cannot read $path\n";
local $/;
my $text = <$fh>;
die "Configuration too large: $path\n" if length($text) > 1024 * 1024;
my (@args, @backends);
my ($depth, $upstreams) = (0, 0);
pos($text) = 0;
while (pos($text) < length($text)) {
    next if $text =~ /\G(?:\s+|\#[^\n]*)/gc;
    if ($text =~ /\G([;{}])/gc) {
        my $end = $1;
        if ($end eq '}') {
            die "Unverifiable directive in $path\n" if @args || !$depth--;
            next;
        }
        my $name = shift @args // '';
        die "Unverifiable directive in $path\n" unless $name =~ /^[a-zA-Z_][a-zA-Z_0-9]*$/;
        s/^(["'])(.*)\1$/$2/s for @args;
        if ($name eq 'include') {
            die "Unverifiable include in $path\n" unless $mode eq 'php' && $end eq ';' &&
                @args == 1 && $args[0] eq '/usr/local/nginx/conf/503include-only.conf';
        } elsif ($name eq 'fastcgi_pass' || ($mode eq 'upstream' && $name eq 'server')) {
            die "Unverifiable backend in $path\n" unless $end eq ';' && @args &&
                # a PHP slot site passes PHP to its slot only, never to the primary as well
                (defined $ENV{WP_PHP_BACKEND} ? $args[0] eq $ENV{WP_PHP_BACKEND} : $args[0] =~ /^(?:127\.0\.0\.1:9000|dft_php)$/) &&
                ($name ne 'fastcgi_pass' || @args == 1);
            push @backends, $args[0];
        }
        if ($end eq '{') {
            die "Unverifiable upstream in $path\n" if $mode eq 'upstream' &&
                ($depth || $name ne 'upstream' || @args != 1 || $args[0] ne 'dft_php' || $upstreams++);
            die "Configuration nesting too deep: $path\n" if ++$depth > 32;
        }
        @args = ();
    } elsif ($text =~ /\G("(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|(?:\$\{[a-zA-Z_0-9]+\}|\\.|[^\s{};"'\\])+)(?=[\s;{})]|\z)/gc) {
        push @args, $1;
    } else {
        die "Unverifiable configuration syntax in $path\n";
    }
}
die "Incomplete configuration in $path\n" if @args || $depth || !@backends ||
    ($mode eq 'upstream' && !$upstreams);
print "$_\n" for @backends;
WP_PHP_BACKENDS
}

wp_php_config_norm() {
  # Only the maintenance include requires a stock-content match.
  sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//' -e '/^#/d' -e '/^$/d' "$1" 2>/dev/null
}

wp_php_preflight() {
  local cli_version fpm_version fpm_pid fpm_exe php_backend upstream_servers stock_php nginx_dump
  if ! cli_version=$(command "${WP_PHP_CLI:-php}" -n -r 'echo PHP_VERSION_ID;' 2>/dev/null) ||
     [[ ! "$cli_version" =~ ^[0-9]{5,6}$ ]] || (( 10#$cli_version < 70400 )); then
    echo "WordPress 7 requires PHP 7.4 or newer for WP-CLI."
    echo "Unable to verify a supported CLI PHP version (PHP_VERSION_ID=${cli_version:-unavailable})."
    echo "Aborting WordPress setup before creating a site. Check the PHP binary in PATH."
    return 1
  fi

  # Tuning such as keepalive, timeouts and buffers does not change the backend.
  if ! php_backend=$(wp_php_config_backends "/usr/local/nginx/conf/${WP_PHP_CONF:-php.conf}" php); then
    echo "Cannot verify every PHP-FPM backend used by ${WP_PHP_CONF:-php.conf}."
    echo "Aborting WordPress setup before creating a site; existing configuration was not changed."
    return 1
  fi
  stock_php=$(wp_php_config_norm "$SCRIPT_DIR/config/nginx/503include-only.conf")
  if [[ -z "$stock_php" || "$(wp_php_config_norm /usr/local/nginx/conf/503include-only.conf)" != "$stock_php" ]]; then
    echo "Cannot verify the custom or missing 503include-only.conf configuration."
    return 1
  fi
  if [[ $'\n'"$php_backend"$'\n' = *$'\ndft_php\n'* ]]; then
    if ! upstream_servers=$(wp_php_config_backends /usr/local/nginx/conf/default_phpupstream.conf upstream) ||
       [[ "$upstream_servers" = *dft_php* ]] ||
       ! nginx_dump=$(command nginx -T 2>/dev/null) ||
       [[ $'\n'"$nginx_dump"$'\n' != *$'\n# configuration file /usr/local/nginx/conf/default_phpupstream.conf:\n'* ]]; then
      echo "Cannot verify every backend in the custom, missing, or inactive dft_php upstream."
      echo "Aborting WordPress setup before creating a site; existing configuration was not changed."
      return 1
    fi
  fi

  # Read the executable serving the generated backend, including an old running
  # executable after a PHP upgrade, instead of trusting the installed binary.
  # Older iproute2 prints ("php-fpm",PID,FD), without the pid=/fd= labels.
  fpm_pid=$(ss -lntp "sport = :${WP_PHP_PORT:-9000}" 2>/dev/null | awk -v listener="127.0.0.1:${WP_PHP_PORT:-9000}" '$4 == listener { print; exit }' | sed -n 's/.*users:(("[^"]*",\(pid=\)\{0,1\}\([0-9][0-9]*\),\(fd=\)\{0,1\}[0-9][0-9]*).*/\2/p')
  if [[ "$fpm_pid" =~ ^[0-9]+$ && -x "/proc/$fpm_pid/exe" ]]; then
    fpm_exe=$(readlink "/proc/$fpm_pid/exe" 2>/dev/null) || fpm_exe=''
    if [[ "$fpm_exe" = "${WP_PHP_FPM:-/usr/local/sbin/php-fpm}" || "$fpm_exe" = "${WP_PHP_FPM:-/usr/local/sbin/php-fpm} (deleted)" ]]; then
      fpm_version=$("/proc/$fpm_pid/exe" -n -v 2>/dev/null) || fpm_version=''
    fi
  fi
  if [[ "$fpm_version" =~ ^PHP\ ([0-9]+)\.([0-9]+)\.[0-9]+.*\(fpm-fcgi\) ]] &&
     (( 10#${BASH_REMATCH[1]} > 7 || (10#${BASH_REMATCH[1]} == 7 && 10#${BASH_REMATCH[2]} >= 4) )); then
    return 0
  fi
  echo "WordPress 7 requires PHP-FPM 7.4 or newer at 127.0.0.1:${WP_PHP_PORT:-9000}."
  echo "Unable to verify a supported running FPM version: ${fpm_version%%$'\n'*}"
  echo "Check the running PHP-FPM service; CLI PHP alone does not establish the web PHP version."
  echo "Aborting WordPress setup before creating a site."
  return 1
}

# menu 22 without prompts (centmin-cli.sh addwpvhost, tools/nvwp.sh): with
# WP_NONINTERACTIVE='y' each answer comes from a variable instead of a prompt
#   CMWP_DOMAIN           domain name without www. (required)
#   CMWP_EMAIL            WordPress admin email address (required)
#   CMWP_SSL              y = self-signed SSL (default), n = no SSL, or a Letsencrypt
#                         certificate (needs LETSENCRYPT_DETECT='y'): le or led staging,
#                         lelive or lelived live; led and lelived make HTTPS the default
#   CMWP_CACHE            cacheenabler (latest Cache Enabler), cacheenabler-legacy (Cache
#                         Enabler 1.4.9), supercache, redis or fastcgicache (needs
#                         WP_FASTCGI_CACHE='y'); empty = cacheenabler, or cacheenabler-legacy
#                         when CACHE_ENABLER_LEGACY_CACHE='y'
#   CMWP_FTPUSER          FTP username (required when PUREFTPD_DISABLED='n')
#   CMWP_FTPPASS          FTP password, empty = auto generated
#   CMWP_ADMINUSER        WordPress admin username and password, both empty = auto generated
#   CMWP_ADMINPASS
#   CMWP_DISPLAYNAME      WordPress admin display name, empty = none
#   CMWP_SUBDIR           install WordPress in this subdirectory i.e. blog, empty = none
#   CMWP_WPLOGIN_PROTECT  y = wp-login.php password protection (default), n = none
#   CMWP_EXCLUDE_MOBILE   y = mobile and tablet visitors skip the page cache (default), n = cached
#   CMWP_THEME_RESPONSIVE n (default), CMWP_CLASSIC_EDITOR y (default),
#   CMWP_AUTOPTIMIZE_GZIP y (default), CMWP_LAZYLOAD y (default)
#   WP_PHPSLOT            PHP-FPM slot for the site (inc/php_slot.inc), empty = primary PHP
wp_noninteractive() {
  [[ "$WP_NONINTERACTIVE" = [yY] ]]
}

# wp_ask <variable> <prompt> <answer without prompts> [prompt default] [hide]
wp_ask() {
  if wp_noninteractive; then
    printf -v "$1" '%s' "$3"
    if [[ -n "${5:-}" ]]; then echo "${2}(hidden)"; else echo "$2$3"; fi
  elif [[ -n "${4:-}" ]]; then
    read -ep "$2" -i "$4" "$1"
  else
    read -ep "$2" "$1"
  fi
}

# y when the value is set, n when empty
wp_yn() {
  if [[ -n "$1" ]]; then echo y; else echo n; fi
}

# an answer that a prompt would ask for again is fatal without prompts
wp_ask_fail() {
  wp_noninteractive || return 0
  echo "Error: $1"
  echo "aborting WordPress vhost creation"
  INSTALL_SITE=invalid
  exit 2
}

# check the answers before menu 22 changes anything
wp_noninteractive_check() {
  local v err=()
  [[ -n "$CMWP_DOMAIN" && "$CMWP_DOMAIN" != *[[:space:]/]* ]] || err+=("CMWP_DOMAIN='$CMWP_DOMAIN' is not a domain name")
  [[ -n "$CMWP_EMAIL" ]] || err+=("CMWP_EMAIL is empty")
  case "${CMWP_SSL:=y}" in
    n|y) cmwp_leopt='' ;;
    le) cmwp_leopt=1 ;;
    led) cmwp_leopt=2 ;;
    lelive) cmwp_leopt=3 ;;
    lelived) cmwp_leopt=4 ;;
    *) err+=("CMWP_SSL='$CMWP_SSL' is not y, n, le, led, lelive or lelived") ;;
  esac
  if [[ "$CMWP_SSL" != n && "$NGINX_VHOSTSSL" != [yY] ]]; then
    err+=("CMWP_SSL='$CMWP_SSL' needs NGINX_VHOSTSSL='y'")
  fi
  if [[ "$CMWP_SSL" = le* ]] && [[ "$LETSENCRYPT_DETECT" != [yY] || ! -f "${SCRIPT_DIR}/addons/acmetool.sh" ]]; then
    err+=("CMWP_SSL='$CMWP_SSL' needs LETSENCRYPT_DETECT='y'")
  fi
  if [[ -z "$CMWP_CACHE" ]]; then
    if [[ "$CACHE_ENABLER_LEGACY_CACHE" = [yY] ]]; then CMWP_CACHE=cacheenabler-legacy; else CMWP_CACHE=cacheenabler; fi
  fi
  [[ "$CMWP_CACHE" =~ ^(cacheenabler|cacheenabler-legacy|supercache|redis|fastcgicache)$ ]] || err+=("CMWP_CACHE='$CMWP_CACHE' is not cacheenabler, cacheenabler-legacy, supercache, redis or fastcgicache")
  if [[ "$PUREFTPD_DISABLED" = [nN] && -z "$CMWP_FTPUSER" ]]; then
    err+=("CMWP_FTPUSER is empty")
  fi
  if [[ -n "$CMWP_ADMINUSER" && -z "$CMWP_ADMINPASS" ]] || [[ -z "$CMWP_ADMINUSER" && -n "$CMWP_ADMINPASS" ]]; then
    err+=("set both CMWP_ADMINUSER and CMWP_ADMINPASS, or neither")
  fi
  if [[ -n "$CMWP_SUBDIR" && ! "${CMWP_SUBDIR#/}" =~ ^[A-Za-z0-9_][A-Za-z0-9_.-]*$ ]]; then
    err+=("CMWP_SUBDIR='$CMWP_SUBDIR' is not a single directory name")
  fi
  # these end up in scripts, logs and the mail, where a line feed starts a new line
  for v in CMWP_FTPUSER CMWP_ADMINUSER CMWP_DISPLAYNAME; do
    [[ "${!v}" != *[[:cntrl:]]* ]] || err+=("$v has a line feed or another control character")
  done
  for v in CMWP_WPLOGIN_PROTECT CMWP_EXCLUDE_MOBILE CMWP_THEME_RESPONSIVE CMWP_CLASSIC_EDITOR CMWP_AUTOPTIMIZE_GZIP CMWP_LAZYLOAD; do
    [[ -z "${!v}" || "${!v}" = [yYnN] ]] || err+=("$v='${!v}' is not y or n")
  done
  (( ${#err[@]} == 0 )) && return 0
  printf 'Error: %s\n' "${err[@]}"
  echo "aborting WordPress vhost creation: nothing was changed"
  INSTALL_SITE=invalid
  exit 2
}

wp_email_ok() {
  local label='[a-zA-Z0-9]([a-zA-Z0-9-]*[a-zA-Z0-9])?'
  # the whole value, where grep would accept one good line of several
  [[ "$1" =~ ^[a-zA-Z0-9._%+-]+@$label([.]$label)*$ ]]
}

# what depends on this server or on a longer check, also before menu 22 changes anything
wp_noninteractive_check_server() {
  local v modules
  wp_email_ok "$CMWP_EMAIL" || wp_ask_fail "CMWP_EMAIL='$CMWP_EMAIL' is not a valid email address"
  modules=$(nginx -V 2>&1)
  if [[ "$CMWP_CACHE" = redis ]]; then
    for v in ngx_cache_purge set-misc-nginx-module redis2-nginx-module ngx_http_redis; do
      [[ "$modules" = *"$v"* ]] || wp_ask_fail "CMWP_CACHE=redis needs the redis nginx modules"
    done
  elif [[ "$CMWP_CACHE" = fastcgicache ]]; then
    [[ "$WP_FASTCGI_CACHE" = [yY] && "$modules" = *ngx_cache_purge* ]] || wp_ask_fail "CMWP_CACHE=fastcgicache needs WP_FASTCGI_CACHE='y' and the ngx_cache_purge nginx module"
  fi
  for v in CMWP_ADMINPASS CMWP_FTPPASS; do
    [[ -n "${!v}" && -x /usr/sbin/cracklib-check ]] || continue
    [[ "$v" != CMWP_FTPPASS || "$PUREFTPD_DISABLED" = [nN] ]] || continue
    [[ "$(cracklib-check <<<"${!v}" | awk -F': ' '{ print $2}')" = OK ]] || wp_ask_fail "$v failed the cracklib-check password strength check"
  done
  vhostname=$CMWP_DOMAIN
  site_install_refuse
  CMWP_DOMAIN=$vhostname
}

# Cache Enabler tracking parameters: a query made only of these is served the cached page.
# The same list is in the $q_ignorearg map (wpcacheenabler_map.conf), the $wpfcgi_ignorearg map
# (wpfastcgi_cache_map.conf) and tools/wp-cache-enabler-generate.sh
wp_ce_tracking='fbclid|ref|mc_(?:cid|eid)|utm_(?:source|medium|campaign|term|content|expid)|gclid|fb_(?:action_ids|action_types|source)|age-verified|usqp|cn-reloaded|_ga|_ke'

# 0 when Cache Enabler version $1 is 1.8.17 or newer, the first release with the CVE-2026-19253 fix
wp_ce_version_ok() {
  [[ "$1" =~ ^[0-9]+(\.[0-9]+)+$ ]] && [[ "$(printf '%s\n' 1.8.17 "$1" | sort -V | head -n1)" = 1.8.17 ]]
}

# Cache Enabler 1.8+ settings for menu 22, run in the WordPress directory. $1 = all for a new
# site, required to keep a site's own expiry and WebP settings. Non-zero when a setting fails,
# such as one that Cache Enabler renamed
wp_ce_settings_apply() {
  local kv rc=0
  local settings=(clear_site_cache_on_saved_post=1 clear_site_cache_on_saved_comment=1
    clear_site_cache_on_changed_plugin=1 compress_cache=0 mobile_cache=1)
  [[ "$1" = all ]] && settings+=(cache_expires=1 cache_expiry_time=6 convert_image_urls_to_webp=0)
  for kv in "${settings[@]}"; do
    \wp option patch update cache_enabler "${kv%%=*}" "${kv#*=}" --format=json --allow-root || rc=1
  done
  # exclude any query with a parameter outside the tracking list: an empty setting uses Cache
  # Enabler's own regex, which checks only the start of the query
  \wp option patch update cache_enabler excluded_query_strings "/(?:^|&)(?!(?:${wp_ce_tracking})(?:=|&|\$))[^&]/" --allow-root || rc=1
  return "$rc"
}

# the mu-plugin Cache Enabler 1.8+ sites need; $1 = the site's wp-content directory
wp_ce_muplugin_write() {
  mkdir -p "$1/mu-plugins" || return 1
  cat > "$1/mu-plugins/cmwp-cache-enabler.php" <<'CMWPCE'
<?php
/*
 * Plugin Name: Centmin Mod Cache Enabler support
 * Description: Added by Centmin Mod menu 22. Cache Enabler skips pages that set a cookie, and each new cached page gets a .gz copy that nginx serves.
 * Version: 1.0
 */
if ( ! defined( 'ABSPATH' ) ) {
	exit;
}

// Don't cache a page whose response sets a cookie: the cached copy would be served to every
// later visitor. Return false from the cmwp_ce_set_cookie_bypass filter for a cookie that is
// the same for every visitor.
add_filter( 'cache_enabler_bypass_cache', function ( $bypass ) {
	if ( $bypass ) {
		return $bypass;
	}
	foreach ( headers_list() as $header ) {
		if ( 0 === stripos( $header, 'set-cookie:' ) && apply_filters( 'cmwp_ce_set_cookie_bypass', true, $header ) ) {
			return true;
		}
	}
	return $bypass;
} );

// Menu 22 sets compress_cache 0, so Cache Enabler writes only the .html file. Write a gzip copy
// beside each new .html file for nginx gzip_static.
add_action( 'cache_enabler_page_cache_created', function ( $url, $id, $index ) {
	foreach ( (array) $index as $dir => $info ) {
		if ( empty( $info['versions'] ) || ! is_array( $info['versions'] ) ) {
			continue;
		}
		foreach ( $info['versions'] as $name => $size ) {
			if ( '.html' !== substr( $name, -5 ) ) {
				continue;
			}
			$file = $dir . '/' . $name;
			$fh   = @fopen( $file, 'rb' );
			if ( false === $fh ) {
				continue;
			}
			// Cache Enabler writes the file under LOCK_EX
			$html = false;
			if ( flock( $fh, LOCK_SH ) ) {
				$html = stream_get_contents( $fh );
				flock( $fh, LOCK_UN );
			}
			fclose( $fh );
			// skip a file that another request has replaced since
			if ( ! is_string( $html ) || strlen( $html ) !== (int) $size ) {
				continue;
			}
			$gz = gzencode( $html, 9 );
			if ( false === $gz ) {
				continue;
			}
			$tmp = $file . '.gz.' . getmypid() . '.tmp';
			if ( false === @file_put_contents( $tmp, $gz ) || ! @rename( $tmp, $file . '.gz' ) ) {
				@unlink( $tmp );
				continue;
			}
			// a cache clear that ran meanwhile deleted the .html: delete its copy too
			clearstatcache( true, $file );
			if ( ! is_file( $file ) ) {
				@unlink( $file . '.gz' );
			}
		}
	}
}, 10, 3 );
CMWPCE
}

# the Cache Enabler nginx include for site $vhostname with WordPress in $WPSUBDIR. The query
# string checks come before the mobile and POST checks, so a tracking-only query can't undo them
wp_ce_include_write() {
cat > "/usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf"<<HFA
    # Block nginx-help log from public viewing
    location ~* /wp-content/uploads/nginx-helper/ { deny all; }

    set \$cache_uri \$request_uri;

    # bypass cache for URLs with a query string
    if (\$query_string != "") {
        set \$cache_uri 'nullcache';
    }

    # a query made only of tracking parameters such as fbclid, gclid or utm_source gets the
    # cached page of its path: \$q_ignorearg map in /usr/local/nginx/conf/wpcacheenabler_map.conf
    # uncomment the rewrite to 302 redirect such a query to the path instead
    if (\$q_ignorearg) {
      set \$check_qurl \$request_uri;
      set \$check_surl \$request_uri;
      set \$cache_uri \$uri;
      #rewrite ^ \$uri? redirect;
    }
    add_header Check-Querystring-Uri "\$check_qurl";
    #add_header Q-Ignore-Arg "\$q_ignorearg";

    # exclude mobile devices from redis caching
    if (\$cmwpcache_device = mobile) { set \$cache_uri 'nullcache'; }

    # bypass cache for POST requests
    if (\$request_method = POST) {
        set \$cache_uri 'nullcache';
    }

    # bypass cache if URLs containing the following strings
    if (\$request_uri ~* "(\?add-to-cart=|\?wc-ajax=|\?wc-api=|/cart/|/my-account/|/checkout/|/shop/checkout/|/wp-json/|/store/checkout/|/customer-dashboard/|/addons/|/wp-admin/|/xmlrpc.php|/wp-(app|cron|login|register|mail).php|wp-.*.php|/feed/|index.php|wp-comments-popup.php|wp-links-opml.php|wp-locations.php|sitemap(_index)?.xml|[a-z0-9_-]+-sitemap([0-9]+)?.xml)") {
        set \$cache_uri 'nullcache';
    }

    # bypass cache if the cookies containing the following strings
    if (\$http_cookie ~* "comment_author|wordpress_[a-f0-9]+|wp-postpass|wordpress_logged_in|wc-api|edd_items_in_cart|woocommerce_items_in_cart|woocommerce_cart_hash|woocommerce_recently_viewed|wc_session_cookie_HASH|wp_woocommerce_session_|wptouch_switch_toggle") {
        set \$cache_uri 'nullcache';
    }

    # bypass cache for woocommerce
    if (\$arg_add-to-cart != "") { set \$cache_uri 'nullcache'; }
    if (\$arg_wc-api != "") { set \$cache_uri 'nullcache'; }

    ## bypass cache for empty woocommerce carts
    #if (\$cookie_woocommerce_items_in_cart != "0") {
    #  set \$cache_uri 'nullcache';
    #}

    # custom sub directory e.g. /blog
    set \$custom_subdir '${WPSUBDIR}';
    #if (\$args ~* s=(.*)) {
    #  set \$cache_uri \$request_uri;
    #  set \$check_surl \$cache_uri;
    #  set \$cache_uri /search/\$1;
    #}
    #add_header Check-Uri "\$check_surl";
    #add_header Set-Uri "\$cache_uri";

    # default html file
    set \$cache_enabler_uri '\${custom_subdir}/wp-content/cache/cache-enabler/\${http_host}\${cache_uri}\${scheme}-index.html';

    # webp html file
    if (\$http_accept ~* "image/webp") {
        set \$cache_enabler_uri_webp '\${custom_subdir}/wp-content/cache/cache-enabler/\${http_host}\${cache_uri}\${scheme}-index-webp.html';
    }

    #if (-f \$document_root\$cache_enabler_uri) {
    #set \$cttls "120s";
    #}
    #expires \$cttls;
HFA
}

################################################################################
# centmin-cli.sh wpcache: move a menu 22 Cache Enabler site to the latest Cache Enabler
wpcache_usage() {
  cat <<'EOF'
Usage: centmin-cli.sh wpcache migrate domain.com [--dry-run]
       centmin-cli.sh wpcache restore domain.com backupdir

  migrate  update a menu 22 Cache Enabler site older than 1.8.17 to the latest release (a
           site on 1.8.17 or newer keeps its version) and give it the settings, mu-plugin
           and nginx include that new menu 22 sites get. The site keeps its own post, path
           and cookie exclusions, expiry, minify and WebP settings; its query string
           exclusion is replaced with menu 22's. It also repairs a site already on Cache
           Enabler 1.5+ that has the old menu 22 settings, or one whose menu 22 install
           left Cache Enabler deactivated. --dry-run shows what it found and would change,
           and changes nothing
  restore  put back the files, settings and plugin states that a migrate run saved in
           backupdir (/root/centminlogs/wpcache/domain.com-DATE)
EOF
}

wpcache_msg() { echo "wpcache: $*"; }
wpcache_fail() { echo "wpcache error: $*"; }

# WP-CLI runs as root on files nginx owns, so WordPress picks the FTP filesystem method until
# WP-CLI adds its 'direct' filter, after wp-settings.php. Cache Enabler 1.8 converts its settings
# during init on the first load after an update, and that fails with "FTP hostname is required".
# --exec adds WP-CLI's filter before WordPress loads
wpcache_wp() {
  \wp --exec='WP_CLI::add_wp_hook("filesystem_method", static function () { return "direct"; }, 99);' "$@"
}

# give the files WP-CLI made as root under wp-content $1 back to nginx: a root-owned
# wp-content/upgrade-temp-backup stops WordPress updating plugins from the dashboard
wpcache_chown() {
  find "$1" -xdev -user root -exec chown -h nginx:nginx {} +
}

wpcache_main() {
  local cmd=${1:-}
  shift
  case "$cmd" in
    migrate) wpcache_migrate "$@" ;;
    restore) wpcache_restore "$@" ;;
    *) wpcache_usage; return 1 ;;
  esac
}

# one wpcache run per site; the site's wp_updater script waits on the same lock
wpcache_lock() {
  exec 97>"/run/centminmod-wpcache-$1.lock" || return 1
  flock -n 97 && return 0
  wpcache_fail "another wpcache run or the $1 WordPress updater holds /run/centminmod-wpcache-$1.lock"
  return 1
}

# check that $1 is a menu 22 Cache Enabler site and set the wpc_* variables; runs in its
# WordPress directory from here on
wpcache_detect() {
  local d=$1 d_re f slot
  wpc_vhosts=() wpc_unit=php-fpm wpc_mobile=y
  for f in "/usr/local/nginx/conf/conf.d/$d.conf" "/usr/local/nginx/conf/conf.d/$d.ssl.conf"; do
    [[ -f "$f" ]] && wpc_vhosts+=("$f")
  done
  wpc_inc="/usr/local/nginx/conf/wpincludes/$d/wpcacheenabler_$d.conf"
  if (( ${#wpc_vhosts[@]} == 0 )) || [[ ! -f "$wpc_inc" ]]; then
    wpcache_fail "$d is not a menu 22 Cache Enabler site: no nginx vhost for it or no $wpc_inc"
    return 1
  fi
  d_re=${d//./\\.}
  for f in "${wpc_vhosts[@]}"; do
    if ! grep -qE "^[[:space:]]*include[[:space:]]+/usr/local/nginx/conf/wpincludes/$d_re/wpcacheenabler_$d_re\.conf[[:space:]]*;" "$f" ||
       ! grep -qE '^[[:space:]]*try_files[[:space:]]+\$cache_enabler_uri_webp[[:space:]]' "$f"; then
      wpcache_fail "$f does not serve Cache Enabler files: its Cache Enabler include or try_files line is commented out or changed"
      return 1
    fi
  done
  wpc_subdir=$(sed -n "s/^[[:space:]]*set \$custom_subdir '\([^']*\)';.*/\1/p" "$wpc_inc" | head -n1)
  if ! grep -q "^[[:space:]]*set \$custom_subdir '" "$wpc_inc" ||
     [[ -n "$wpc_subdir" && ! "$wpc_subdir" =~ ^(/[A-Za-z0-9_][A-Za-z0-9_.-]*)+$ ]]; then
    wpcache_fail "cannot read the WordPress directory from set \$custom_subdir in $wpc_inc"
    return 1
  fi
  wpc_wpdir="/home/nginx/domains/$d/public$wpc_subdir"
  if [[ ! -f "$wpc_wpdir/wp-config.php" || ! -d "$wpc_wpdir/wp-content/plugins/cache-enabler" ]]; then
    wpcache_fail "no WordPress with Cache Enabler in $wpc_wpdir"
    return 1
  fi
  if grep -Eq "^[[:space:]]*define[[:space:]]*\([[:space:]]*['\"]MULTISITE['\"][[:space:]]*,[[:space:]]*true" "$wpc_wpdir/wp-config.php"; then
    wpcache_fail "$d is a WordPress multisite: wpcache migrate handles single sites only"
    return 1
  fi
  if pgrep -f "wp_updater_${d_re}\.sh" >/dev/null 2>&1; then
    wpcache_fail "/root/tools/wp_updater_$d.sh is running: try again when it finishes"
    return 1
  fi
  # a site on a PHP-FPM slot includes phpXY.conf or phpXY-wpsc.conf (inc/php_slot.inc)
  slot=$(grep -hoE '^[^#]*include[[:space:]]+/usr/local/nginx/conf/php[0-9]{2}(-wpsc|-rediscache)?\.conf' "${wpc_vhosts[@]}" | grep -oE 'php[0-9]{2}' | sort -u)
  if [[ "$slot" = *$'\n'* ]]; then
    wpcache_fail "the $d vhost files include more than one PHP slot: $(echo $slot)"
    return 1
  fi
  [[ -z "$slot" ]] || wpc_unit="${slot}-fpm"
  grep -q "^[[:space:]]*if (\$cmwpcache_device = mobile)" "$wpc_inc" || wpc_mobile=n
  cd "$wpc_wpdir" || return 1
  wpc_ver=$(wpcache_wp plugin get cache-enabler --field=version --allow-root 2>/dev/null)
  if [[ -z "$wpc_ver" ]]; then
    wpcache_fail "WP-CLI could not read the Cache Enabler version in $wpc_wpdir"
    return 1
  fi
  wpc_active=n wpc_bpu=n wpc_bpu_active=n
  wpcache_wp plugin is-active cache-enabler --allow-root >/dev/null 2>&1 && wpc_active=y
  wpcache_wp plugin is-installed block-specific-plugin-updates --allow-root >/dev/null 2>&1 && wpc_bpu=y
  wpcache_wp plugin is-active block-specific-plugin-updates --allow-root >/dev/null 2>&1 && wpc_bpu_active=y
  wpc_home=$(wpcache_wp option get home --allow-root 2>/dev/null)
  if [[ ! "$wpc_home" =~ ^(https?)://([A-Za-z0-9.-]+)(:([0-9]+))?(/[^?#]*)?$ ]]; then
    wpcache_fail "cannot use the WordPress home URL '$wpc_home'"
    return 1
  fi
  wpc_scheme=${BASH_REMATCH[1]} wpc_host=${BASH_REMATCH[2]} wpc_port=${BASH_REMATCH[4]} wpc_path=${BASH_REMATCH[5]%/}
  if [[ -z "$wpc_port" ]]; then
    if [[ "$wpc_scheme" = https ]]; then wpc_port=443; else wpc_port=80; fi
  fi
  wpc_curl=(curl -sS --max-time 60 -H 'Accept: text/html' --resolve "$wpc_host:$wpc_port:127.0.0.1")
  [[ "$wpc_scheme" = http ]] || wpc_curl+=(-k)
}

# put back what a migrate run saved in backup dir $1 (wpcache migrate's failure path and
# wpcache restore). Non-zero when a step failed
wpcache_rollback() {
  local bak=$1 line k v d='' wpdir='' unit='' ce_active='' bpu='' bpu_active='' absent=() p opt rc=0 wc
  while IFS= read -r line; do
    k=${line%%=*} v=${line#*=}
    case "$k" in
      domain) d=$v ;; wpdir) wpdir=$v ;; unit) unit=$v ;; ce_active) ce_active=$v ;;
      bpu) bpu=$v ;; bpu_active) bpu_active=$v ;; absent) absent+=("$v") ;;
    esac
  done < "$bak/meta"
  if [[ ! "$wpdir" =~ ^/home/nginx/domains/${d//./\\.}/public(/[A-Za-z0-9_][A-Za-z0-9_.-]*)*$ || ! -d "$wpdir" ||
        ! "$unit" =~ ^php([0-9]{2})?-fpm$ || ! -f "$bak/files.tar.gz" ]]; then
    wpcache_fail "$bak does not hold a usable wpcache backup"
    return 1
  fi
  wc="$wpdir/wp-content"
  wpcache_msg "restoring $d from $bak"
  # migrate creates only files under wp-content: remove those that did not exist before
  for p in "${absent[@]}"; do
    [[ "$p" = "$wc/"* && "$p" != *..* ]] && rm -rf -- "$p"
  done
  rm -rf -- "$wc/plugins/cache-enabler" "$wc/settings/cache-enabler"
  tar xzpf "$bak/files.tar.gz" -C / 2>/dev/null || rc=1
  cd "$wpdir" || return 1
  if [[ "$ce_active" = y ]]; then
    wpcache_wp plugin activate cache-enabler --allow-root || rc=1
  else
    wpcache_wp plugin deactivate cache-enabler --allow-root >/dev/null 2>&1
  fi
  if [[ "$bpu" = y && "$bpu_active" = y ]]; then
    wpcache_wp plugin activate block-specific-plugin-updates --allow-root || rc=1
  elif [[ "$bpu" = y ]]; then
    wpcache_wp plugin deactivate block-specific-plugin-updates --allow-root >/dev/null 2>&1
  fi
  for opt in cache-enabler cache_enabler bpu_update_blocked_plugins; do
    if [[ -f "$bak/option-$opt.json" ]]; then
      wpcache_wp option update "$opt" --format=json --allow-root < "$bak/option-$opt.json" || rc=1
    else
      wpcache_wp option delete "$opt" --allow-root >/dev/null 2>&1
    fi
  done
  # plugin activation can rewrite the drop-in and wp-config.php: put the saved files back again
  for p in "${absent[@]}"; do
    [[ "$p" = "$wc/"* && "$p" != *..* ]] && rm -rf -- "$p"
  done
  tar xzpf "$bak/files.tar.gz" -C / 2>/dev/null || rc=1
  wpcache_chown "$wc"
  cmservice "$unit" reload || rc=1
  rm -rf "$wc/cache/cache-enabler/"*
  if nginx -t >/dev/null 2>&1; then
    cmservice nginx reload || rc=1
  else
    nginx -t
    rc=1
  fi
  if [[ "$rc" -eq 0 ]]; then
    wpcache_msg "$d restored from $bak"
  else
    wpcache_fail "a restore step failed for $d: compare the site with $bak/files.tar.gz and the option-*.json files in $bak"
  fi
  return "$rc"
}

wpcache_undo() {
  trap - INT TERM HUP
  wpcache_fail "$1"
  if wpcache_rollback "$wpc_bak"; then
    wpcache_fail "nothing was migrated: $wpc_domain is back on its previous Cache Enabler setup"
  else
    wpcache_fail "$wpc_domain was not migrated, and it is not fully back on its previous setup. Fix the errors above, then run: centmin-cli.sh wpcache restore $wpc_domain $wpc_bak"
  fi
  return 1
}

# put the per-site lock lines into a wp_updater script that predates them
wpcache_updater_lock() {
  local u=$1 d=$2
  [[ -f "$u" ]] || return 0
  grep -q 'centminmod-wpcache-' "$u" && return 0
  if ! grep -q '^#/usr/bin/wp cli update --allow-root$' "$u"; then
    wpcache_msg "WARN: $u has no '#/usr/bin/wp cli update --allow-root' line to put the wpcache lock lines before: add them by hand from a new menu 22 site's updater"
    return 0
  fi
  awk -v d="$d" '/^#\/usr\/bin\/wp cli update --allow-root$/ && !done {
      print "# wait for a centmin-cli.sh wpcache migrate run on this site"
      print "exec 98>/run/centminmod-wpcache-" d ".lock"
      print "flock -w 600 98 || { echo \"skipping updates: centmin-cli.sh wpcache migrate " d " is still running\"; exit 1; }"
      done = 1
    } { print }' "$u" > "$u.wpcache" && cat "$u.wpcache" > "$u"
  rm -f "$u.wpcache"
}

wpcache_migrate() {
  local d=${1:-} dry=n f p opt ver optver incl code wc list new_list e kept=() files=() absent=()
  local vhostname WPSUBDIR html url
  case "${2:-}" in
    '') ;;
    --dry-run) dry=y ;;
    *) wpcache_usage; return 1 ;;
  esac
  if [[ ! "$d" =~ ^[A-Za-z0-9][A-Za-z0-9.-]*$ ]]; then
    wpcache_usage
    return 1
  fi
  wpc_domain=$d
  if [[ "$dry" = n ]]; then
    wpcache_lock "$d" || return 1
  fi
  wpcache_detect "$d" || return 1
  wc="$wpc_wpdir/wp-content"
  wpcache_msg "site: $d, WordPress in $wpc_wpdir, home $wpc_home"
  wpcache_msg "Cache Enabler $wpc_ver ($( [[ "$wpc_active" = y ]] && echo active || echo inactive )), PHP-FPM $wpc_unit, mobile visitors $( [[ "$wpc_mobile" = y ]] && echo 'skip the page cache' || echo 'get the cached desktop page' )"
  if [[ "$dry" = y ]]; then
    wpcache_msg "would back up the site's Cache Enabler files, wp-config.php, vhosts, include and options to ${CENTMINLOGDIR:-/root/centminlogs}/wpcache/$d-DATE"
    wpcache_msg "would rewrite $wpc_inc (query string checks before the mobile and POST checks) and turn off open_file_cache in location / of ${wpc_vhosts[*]}"
    [[ "$wpc_bpu" = n ]] || wpcache_msg "would remove Cache Enabler from the Block Specific Plugin Updates list"
    if wp_ce_version_ok "$wpc_ver"; then
      wpcache_msg "would keep Cache Enabler $wpc_ver (1.8.17 or newer)"
    else
      wpcache_msg "would update Cache Enabler $wpc_ver to the latest version from WordPress.org"
    fi
    [[ "$wpc_active" = y ]] || wpcache_msg "would activate Cache Enabler"
    wpcache_msg "would set compress_cache 0, mobile_cache 1, the clear_site_cache_on_* settings and excluded_query_strings, add wp-content/mu-plugins/cmwp-cache-enabler.php, reload $wpc_unit and nginx, and clear the page cache"
    wpcache_msg "dry run: nothing was changed"
    return 0
  fi

  # 3. backup: 0700, it holds wp-config.php
  wpc_bak="${CENTMINLOGDIR:-/root/centminlogs}/wpcache/$d-$(date +"%Y%m%d-%H%M%S")"
  if ! ( umask 077 && mkdir -p "$wpc_bak" ) || ! chmod 700 "$wpc_bak"; then
    wpcache_fail "could not create $wpc_bak"
    return 1
  fi
  for p in "$wc/plugins/cache-enabler" "$wc/advanced-cache.php" "$wc/settings/cache-enabler" \
    "$wc/mu-plugins/cmwp-cache-enabler.php" "$wpc_wpdir/wp-config.php" "${wpc_vhosts[@]}" \
    "$wpc_inc" "/root/tools/wp_updater_$d.sh"; do
    if [[ -e "$p" || -L "$p" ]]; then files+=("$p"); else absent+=("$p"); fi
  done
  if [[ -L "$wc/advanced-cache.php" ]]; then
    p=$(readlink -f "$wc/advanced-cache.php")
    [[ -f "$p" ]] && files+=("$p")
  fi
  if ! tar czpf "$wpc_bak/files.tar.gz" "${files[@]}" 2>/dev/null; then
    wpcache_fail "could not back up the $d files to $wpc_bak: nothing was changed"
    return 1
  fi
  for opt in cache-enabler cache_enabler bpu_update_blocked_plugins; do
    wpcache_wp option get "$opt" --format=json --allow-root > "$wpc_bak/option-$opt.json" 2>/dev/null || rm -f "$wpc_bak/option-$opt.json"
  done
  {
    echo "domain=$d"
    echo "wpdir=$wpc_wpdir"
    echo "unit=$wpc_unit"
    echo "ce_active=$wpc_active"
    echo "bpu=$wpc_bpu"
    echo "bpu_active=$wpc_bpu_active"
    for p in "${absent[@]}"; do echo "absent=$p"; done
  } > "$wpc_bak/meta"
  cp -a "$wpc_inc" "$wpc_bak/include.old"
  wpcache_msg "backup: $wpc_bak"
  trap 'wpcache_undo "interrupted"; exit 130' INT TERM HUP

  # 4. nginx: the current include, open_file_cache off where nginx serves the cache files
  vhostname=$d WPSUBDIR=$wpc_subdir
  wp_ce_include_write || { wpcache_undo "could not write $wpc_inc"; return 1; }
  if [[ "$wpc_mobile" = n ]]; then
    sed -i "s|^    if (\$cmwpcache_device = mobile) { set \$cache_uri 'nullcache'; }|#    if (\$cmwpcache_device = mobile) { set \$cache_uri 'nullcache'; }|" "$wpc_inc"
  fi
  if ! diff -u "$wpc_bak/include.old" "$wpc_inc" > "$wpc_bak/include.diff"; then
    wpcache_msg "rewrote $wpc_inc: re-apply any edits of your own to it, see $wpc_bak/include.diff"
  fi
  for f in "${wpc_vhosts[@]}"; do
    awk 'pending && /^[[:space:]]*#?open_file_cache[[:space:]]+off;/ { sub(/#open_file_cache/, "open_file_cache"); print; pending = 0; next }
      pending { print "  open_file_cache off;"; pending = 0 }
      { print }
      /^[[:space:]]*try_files[[:space:]]+\$cache_enabler_uri_webp[[:space:]]/ { pending = 1 }
      END { if (pending) print "  open_file_cache off;" }' "$f" > "$f.wpcache" && cat "$f.wpcache" > "$f"
    rm -f "$f.wpcache"
  done
  if ! nginx -t >/dev/null 2>&1; then
    nginx -t
    wpcache_undo "nginx -t failed with the new Cache Enabler include"
    return 1
  fi

  # 5. Block Specific Plugin Updates: let Cache Enabler update, keep the site's other entries
  if [[ "$wpc_bpu" = y ]]; then
    list=$(wpcache_wp option get bpu_update_blocked_plugins --allow-root 2>/dev/null)
    while IFS= read -r e; do
      [[ -n "$e" && "$e" != cache-enabler/cache-enabler.php ]] && kept+=("$e")
    done < <(sed 's/###/\n/g' <<< "$list")
    printf -v new_list '%s###' "${kept[@]}"
    new_list=${new_list%###}
    if [[ "$new_list" != "$list" ]]; then
      wpcache_wp option update bpu_update_blocked_plugins "$new_list" --allow-root || { wpcache_undo "could not update bpu_update_blocked_plugins"; return 1; }
    fi
    if [[ -z "$new_list" && "$wpc_bpu_active" = y ]]; then
      wpcache_wp plugin deactivate block-specific-plugin-updates --allow-root || { wpcache_undo "could not deactivate Block Specific Plugin Updates"; return 1; }
    fi
  fi

  # 6. Cache Enabler 1.8.17+, active
  if ! wp_ce_version_ok "$wpc_ver"; then
    wpcache_msg "updating Cache Enabler $wpc_ver to the latest version"
    wpcache_wp transient delete update_plugins --network --allow-root >/dev/null 2>&1
    wpcache_wp plugin update cache-enabler --allow-root || { wpcache_undo "the Cache Enabler update failed"; return 1; }
  fi
  if [[ "$wpc_active" = n ]]; then
    wpcache_wp plugin activate cache-enabler --allow-root || { wpcache_undo "could not activate Cache Enabler"; return 1; }
  fi
  ver=$(wpcache_wp plugin get cache-enabler --field=version --allow-root 2>/dev/null)
  wp_ce_version_ok "$ver" || { wpcache_undo "Cache Enabler is '$ver' after the update: menu 22 needs 1.8.17 or newer"; return 1; }

  # 7. one request through the site: Cache Enabler upgrades its settings on the first load after
  # an update (often already the WP-CLI read above) and writes the new drop-in, checked below;
  # the query string keeps nginx from serving a cached page instead
  code=$("${wpc_curl[@]}" -o /dev/null -w '%{http_code}' "${wpc_home%/}/?cmwp_ce_migrate=$RANDOM$RANDOM")
  optver=$(wpcache_wp option pluck cache_enabler version --allow-root 2>/dev/null)
  if [[ "$optver" != "$ver" ]]; then
    wpcache_undo "Cache Enabler did not convert its settings (settings version '$optver', plugin $ver, HTTP $code from ${wpc_home%/}/)"
    return 1
  fi
  if ! grep -q 'constants.php' "$wc/advanced-cache.php" 2>/dev/null ||
     ! grep -Eq "^[[:space:]]*define[[:space:]]*\([[:space:]]*['\"]WP_CACHE['\"][[:space:]]*,[[:space:]]*true[[:space:]]*\)" "$wpc_wpdir/wp-config.php" ||
     ! compgen -G "$wc/settings/cache-enabler/*.php" >/dev/null; then
    wpcache_undo "Cache Enabler $ver did not write its drop-in, settings file or WP_CACHE line"
    return 1
  fi

  # 8. menu 22's required settings; the site's own exclusions, expiry and minify settings stay
  if [[ -f "$wpc_bak/option-cache-enabler.json" ]]; then
    incl=$(php -r '$o = json_decode(file_get_contents($argv[1]), true); echo is_array($o) && isset($o["incl_parameters"]) && is_string($o["incl_parameters"]) ? $o["incl_parameters"] : "";' "$wpc_bak/option-cache-enabler.json" 2>/dev/null)
    if [[ -n "$incl" ]]; then
      wpcache_msg "Cache Enabler 1.8 has no incl_parameters setting: '$incl' is replaced by menu 22's excluded_query_strings, which caches a query made only of tracking parameters"
    fi
  fi
  wp_ce_settings_apply required || { wpcache_undo "could not apply the menu 22 Cache Enabler settings"; return 1; }

  # 9. files
  wp_ce_muplugin_write "$wc" || { wpcache_undo "could not write $wc/mu-plugins/cmwp-cache-enabler.php"; return 1; }
  rm -f "$wc"/plugins/cache-enabler/settings/cache-enabler-advcache-*.json
  wpcache_chown "$wc"
  wpcache_updater_lock "/root/tools/wp_updater_$d.sh" "$d"

  # 10. PHP-FPM drops its cached copies of the old plugin, then the page cache, then nginx
  cmservice "$wpc_unit" reload || { wpcache_undo "could not reload $wpc_unit"; return 1; }
  rm -rf "$wc/cache/cache-enabler/"*
  if ! nginx -t >/dev/null 2>&1 || ! cmservice nginx reload; then
    wpcache_undo "nginx did not reload"
    return 1
  fi
  trap - INT TERM HUP
  wpcache_msg "$d now runs Cache Enabler $ver"

  # 11. checks: a WARN leaves the migration in place
  url="${wpc_home%/}/"
  html="$wc/cache/cache-enabler/$wpc_host$wpc_path/$wpc_scheme-index.html"
  "${wpc_curl[@]}" --compressed -D "$wpc_bak/check1.headers" -o /dev/null "$url"
  if grep -qi '^set-cookie:' "$wpc_bak/check1.headers"; then
    wpcache_msg "WARN: the home page sets a cookie for visitors, so Cache Enabler does not cache it (see $wpc_bak/check1.headers)"
  fi
  sleep 1
  "${wpc_curl[@]}" --compressed -D "$wpc_bak/check2.headers" -o "$wpc_bak/check2.body" "$url"
  if grep -q 'Cache Enabler by KeyCDN' "$wpc_bak/check2.body" && ! grep -qi '^x-cache-handler:' "$wpc_bak/check2.headers"; then
    wpcache_msg "PASS: nginx serves the cached home page"
  else
    wpcache_msg "WARN: the second home page request was not served from the nginx page cache"
  fi
  if [[ -f "$html.gz" ]] && gzip -dc "$html.gz" | cmp -s - "$html"; then
    wpcache_msg "PASS: $html.gz matches $html"
  else
    wpcache_msg "WARN: no matching .gz copy of $html"
  fi
  if "${wpc_curl[@]}" --compressed "${url}?s=cmwp$RANDOM" | grep -q 'Cache Enabler by KeyCDN'; then
    wpcache_msg "WARN: a search request was served from the page cache"
  else
    wpcache_msg "PASS: a search request goes to PHP"
  fi
  rm -f "$wpc_bak/check2.body"
  wpcache_msg "to undo: centmin-cli.sh wpcache restore $d $wpc_bak"
}

wpcache_restore() {
  local d=${1:-} bak=${2:-} base
  if [[ ! "$d" =~ ^[A-Za-z0-9][A-Za-z0-9.-]*$ || -z "$bak" ]]; then
    wpcache_usage
    return 1
  fi
  base=$(readlink -f "${CENTMINLOGDIR:-/root/centminlogs}")/wpcache
  bak=$(readlink -f -- "$bak")
  if [[ "$bak" != "$base/$d-"* || ! -f "$bak/meta" ]] || ! grep -qxF "domain=$d" "$bak/meta"; then
    wpcache_fail "$2 is not a wpcache migrate backup of $d in $base"
    return 1
  fi
  wpcache_lock "$d" || return 1
  wpcache_rollback "$bak"
}

fastcgicache_zonesetup() {
  FASTCGICACHE_TOTALMEM=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
  if [[ "$FASTCGICACHE_TOTALMEM" -le '1048576' ]]; then
    FASTCGICACHE_MEMSIZE=20
    FASTCGICACHE_MAXSIZE=30
    FASTCGICACHE_LOADERFILES=500
    FASTCGICACHE_LOADERTHRESHOLD=1000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '1048576' && "$FASTCGICACHE_TOTALMEM" -le '2097152' ]]; then
    FASTCGICACHE_MEMSIZE=30
    FASTCGICACHE_MAXSIZE=60
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '2097152' && "$FASTCGICACHE_TOTALMEM" -le '3145728' ]]; then
    FASTCGICACHE_MEMSIZE=45
    FASTCGICACHE_MAXSIZE=90
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '3145728' && "$FASTCGICACHE_TOTALMEM" -le '4194304' ]]; then
    FASTCGICACHE_MEMSIZE=60
    FASTCGICACHE_MAXSIZE=120
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '4194304' && "$FASTCGICACHE_TOTALMEM" -le '8388608' ]]; then
    FASTCGICACHE_MEMSIZE=90
    FASTCGICACHE_MAXSIZE=180
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '8388608' && "$FASTCGICACHE_TOTALMEM" -le '16777216' ]]; then
    FASTCGICACHE_MEMSIZE=120
    FASTCGICACHE_MAXSIZE=240
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '16777216' && "$FASTCGICACHE_TOTALMEM" -le '33554432' ]]; then
    FASTCGICACHE_MEMSIZE=180
    FASTCGICACHE_MAXSIZE=360
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '33554432' && "$FASTCGICACHE_TOTALMEM" -le '67108864' ]]; then
    FASTCGICACHE_MEMSIZE=240
    FASTCGICACHE_MAXSIZE=480
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '67108864' && "$FASTCGICACHE_TOTALMEM" -le '134217728' ]]; then
    FASTCGICACHE_MEMSIZE=300
    FASTCGICACHE_MAXSIZE=600
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '134217728' && "$FASTCGICACHE_TOTALMEM" -le '268435456' ]]; then
    FASTCGICACHE_MEMSIZE=450
    FASTCGICACHE_MAXSIZE=900
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  elif [[ "$FASTCGICACHE_TOTALMEM" -gt '268435456' ]]; then
    FASTCGICACHE_MEMSIZE=600
    FASTCGICACHE_MAXSIZE=1200
    FASTCGICACHE_LOADERFILES=1000
    FASTCGICACHE_LOADERTHRESHOLD=2000
  fi
cat >> "/usr/local/nginx/conf/wpfastcgi_cache_path_includes.conf"<<FCD
fastcgi_cache_path  /home/fastcgicache_wp/${fastcgicache_name} levels=1:2 keys_zone=$fastcgicache_name:${FASTCGICACHE_MEMSIZE}m inactive=1h max_size=${FASTCGICACHE_MAXSIZE}m loader_files=${FASTCGICACHE_LOADERFILES} loader_threshold=${FASTCGICACHE_LOADERTHRESHOLD};
FCD
}

wpinstall() {
    if [ ! -f /usr/bin/wp ]; then
      cecho "------------------------------------------------------------" $boldgreen
      cecho "Installing wpcli.sh" $boldyellow
      cecho "------------------------------------------------------------" $boldgreen
      if [ -d "${SCRIPT_DIR}/addons" ]; then
        cd ${SCRIPT_DIR}/addons      
      fi
      chmod +x wpcli.sh
      ./wpcli.sh install || { cecho "WP-CLI install failed: menu 22 needs /usr/bin/wp, see the wp-cli: messages above" $boldyellow; return 1; }
    else
      cecho "------------------------------------------------------------" $boldgreen
      cecho "Update wp-cli tool" $boldyellow
      cecho "------------------------------------------------------------" $boldgreen
      if [ -d "${SCRIPT_DIR}/addons" ]; then
        cd ${SCRIPT_DIR}/addons      
      fi
      chmod +x wpcli.sh
      ./wpcli.sh update || { cecho "no working /usr/bin/wp: menu 22 needs it, see the wp-cli: messages above" $boldyellow; return 1; }
    fi
}

installredisserver() {
  if [[ "$(ps -C redis-server | grep redis-server >/dev/null 2>&1; echo $?)" != '0' ]]; then
    echo
    echo "Install & Setup Redis Server from REMI YUM Repo"
    echo
    yum -y install redis --enablerepo=remi --disableplugin=priorities
    if [[ -z "$(grep '^vm.overcommit_memory' /etc/sysctl.conf)" ]]; then
      echo "vm.overcommit_memory = 1" >> /etc/sysctl.conf
      sysctl -p
    fi
    if [ -f /etc/redis.conf ]; then
      if [[ -z "$(grep '^maxmemory 111mb' /etc/redis.conf)" ]]; then
        echo "maxmemory 111mb" >> /etc/redis.conf
        grep '^maxmemory 111mb' /etc/redis.conf
        fi
      if [[ -z "$(grep '^maxmemory-policy allkeys-lru' /etc/redis.conf)" ]]; then
        echo "maxmemory-policy allkeys-lru" >> /etc/redis.conf
        grep '^maxmemory-policy allkeys-lru' /etc/redis.conf
      fi
      if [[ -z "$(grep '^maxmemory-samples 10' /etc/redis.conf)" ]]; then
        echo "maxmemory-samples 10" >> /etc/redis.conf
        grep '^maxmemory-samples 10' /etc/redis.conf
      fi
    fi
    if [ -d /run/systemd/system ]; then
      systemctl enable redis
      systemctl restart redis
    else
      chkconfig redis on
      service redis restart
    fi
    echo
    echo "Redis server installed with config file at /etc/redis.conf"
    echo
  fi
}

dbsetup() {
  SALT=$(/usr/bin/openssl rand -base64 14 | tr -dc 'a-zA-Z0-9')
  DBN=$RANDOM
  DBNB=$RANDOM
  DBNC=$RANDOM
  DBND=$RANDOM
  DBNE=$RANDOM
  DB="wp${DBNE}${DBN}db_${DBND}"
  DBUSER="wpdb${DBND}u${DBNB}"
  DBPASS="wpdb${SALT}p${DBNC}"
  ${ALIAS_MYSQLADMIN} create $DB
  ${ALIAS_MYSQL} -e "CREATE USER $DBUSER@'localhost' IDENTIFIED BY '$DBPASS';"
  ${ALIAS_MYSQL} -e "GRANT index, select, insert, delete, update, create, drop, alter, create temporary tables, execute, lock tables, create view, show view, create routine, alter routine, trigger ON ${DB}.* TO ${DBUSER}@'localhost'; FLUSH PRIVILEGES;"
}

wpinfo_notice() {
cecho "---------------------------------------------------------------" $boldyellow
cecho "Important Information" $boldgreen
cecho "---------------------------------------------------------------" $boldyellow
echo
echo "You are about to create an Wordpress based Nginx vhost site with"
echo "or without HTTPS/SSL support."
echo "Also read the continually updated Getting Started Guide"
echo "at centminmod.com/getstarted.html if you haven't already"
cecho "---------------------------------------------------------------" $boldyellow
echo "403 Permission denied message handling"
echo "if after vhost site setup you encounter 403 permission denied errors,"
echo "check https://community.centminmod.com/threads/11215/ to see if your"
echo "site needs tools/autoprotect.sh tweaking & whitelisting"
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
# check mysql server is running
${ALIAS_MYSQLADMIN} -s ping >/dev/null 2>&1
CHECKMYSQL_PING=$?
if [[ "$CHECKMYSQL_PING" -ne '0' ]]; then
  echo
  echo "!!  Error: MariaDB MySQL Server is not running  !!"
  echo "Please make sure MariaDB MySQL Server is running first"
  echo "aborting centmin.sh menu option 22 run..."
  exit 1
fi
echo
wp_ask dovhost_continue "Do you want to continue with Nginx vhost site creation ? [y/n] " y
echo

if [[ "$dovhost_continue" != [yY] ]]; then
  echo "aborting Wordpress + Nginx vhost setup..."
  exit
fi
}

sslvhost() {

cecho "---------------------------------------------------------------" $boldyellow
cecho "SSL Vhost Setup..." $boldgreen
cecho "---------------------------------------------------------------" $boldyellow
echo ""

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
    LISTENOPT="ssl http2${ADD_REUSEPORT}"
  else
    LISTENOPT='ssl http2'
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

wpacctsetup() {
if wp_noninteractive; then
  wp_noninteractive_check
  wp_noninteractive_check_server
fi
# PHP-FPM slots (inc/php_slot.inc): pick the PHP for this site before the preflight checks it
if declare -F wp_php_select >/dev/null && ! wp_php_select; then
  [[ -z "$WP_PHPSLOT" ]] || INSTALL_SITE=invalid
  return 1
fi
wp_php_preflight || return 1
PUREUSER=nginx
PUREGROUP=nginx
    if [ "$SECOND_IP" ]; then
      CNIP="$SECOND_IP"
    else
      if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
        CNIP=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Nginx Wordpress Vhost IP CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v3 | jq -r '.ip')
      elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
        CNIP=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Nginx Wordpress Vhost IP CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
      fi
    fi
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

wpinstall || return 1
# WP-CLI (a phar) runs under the first php in PATH: use the site's PHP slot when one was picked
[[ -z "${WP_PHPSLOT_ID:-}" ]] || export PATH="/usr/local/php${WP_PHPSLOT_ID}/bin:$PATH"
  WPSALT=$(/usr/bin/openssl rand -base64 21 | tr -dc 'a-zA-Z0-9')
  WPSALTB=$(/usr/bin/openssl rand -base64 14 | tr -dc 'a-zA-Z0-9')
  WPN=$RANDOM
  WPNB=$RANDOM
  WPADMINUSER="z${WPSALT}wp${WPNB}"
  WPADMINUSER=$(echo $WPADMINUSER | sed -e 's|\/||g' -e 's|\+||g')
  WPADMINPASS="z${WPSALTB}wps${WPN}"
  WPADMINPASS=$(echo $WPADMINPASS | sed -e 's|\/||g' -e 's|\+||g')
 
if [ ! -d /root/tools ]; then
  mkdir -p /root/tools
fi

echo
cecho "-------------------------------------------------------------" $boldyellow
cecho "Setup full Nginx vhost + Wordpress + WP Plugins" $boldgreen
cecho "-------------------------------------------------------------" $boldyellow
echo

wpinfo_notice

wp_ask vhostname "Enter vhost domain name you want to add (without www. prefix): " "$CMWP_DOMAIN"

site_install_name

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

TESTVHOST=$(echo $vhostname | grep '/')
while [[ "$TESTVHOST" ]]; do
  echo "!! only domain.com or subdomain.domain.com supported !!"
  echo "   subdirectory is not supported right now"
  wp_ask_fail "CMWP_DOMAIN='$vhostname' is not a domain name"
  read -ep "re-enter vhost domain name you want to add (without www. prefix): " vhostname
  TESTVHOST=$(echo $vhostname | grep '/')
  echo
done

# a name that is not valid, an existing site or a broken nginx configuration stops the run after the
# last question, so that answers fed to this menu never reach the main menu. nvwp stopped before
site_install_name

if [[ "$NGINX_VHOSTSSL" = [yY] ]]; then
  echo
  wp_ask vhostssl "Create a self-signed SSL certificate Nginx vhost? [y/n]: " "$([[ "$CMWP_SSL" = n ]] && echo n || echo y)"
  if [[ -f "${SCRIPT_DIR}/addons/acmetool.sh" && "$LETSENCRYPT_DETECT" = [yY] ]]; then
    wp_ask vhostssl_le "Get Letsencrypt SSL certificate Nginx vhost? [y/n]: " "$(wp_yn "$cmwp_leopt")"
    if [[ "$vhostssl_le" = [yY] ]]; then
      echo
      echo "You have 4 options: "
      echo "1. issue staging test cert with HTTP + HTTPS (untrusted)"
      echo "2. issue staging test cert with HTTPS default (untrusted)"
      echo "3. issue live cert with HTTP + HTTPS (trusted)"
      echo "4. issue live cert with HTTPS default (trusted)"
      wp_ask vhostssl_opt "Enter option number 1-4: " "$cmwp_leopt"
      if [[ "$vhostssl_opt" = '1' ]]; then
        vhostssl='le'
      elif [[ "$vhostssl_opt" = '2' ]]; then
        vhostssl='led'
        wpcli_ssldefault=1
      elif [[ "$vhostssl_opt" = '3' ]]; then
        vhostssl='lelive'
      elif [[ "$vhostssl_opt" = '4' ]]; then
        vhostssl='lelived'
        wpcli_ssldefault=1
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

echo "Theme Setup: "
wp_ask responsivetheme "Install CyberChimps Responsive Theme (cyberchimps.com/responsive-theme/) [y/n]: " "${CMWP_THEME_RESPONSIVE:-n}" n

echo
echo "Wordpress Setup: "
echo
echo "Not a fan of Gutenberg Editor ? You can switch to Classic Editor"
echo "If you run into Gutenberg Editor issues, you can later switch to"
echo "the Classic Editor https://wordpress.org/plugins/classic-editor/"
wp_ask wpclassic_editor "Install Classic Editor Wordpress Plugin ? [y/n]: " "${CMWP_CLASSIC_EDITOR:-y}" y

echo
echo "Autoptimize WP Plugin is installed by default. Do you want to install"
echo "companion Autoptimize Gzip Plugin to precompresses js/css optimized files"
echo "details at https://community.centminmod.com/threads/15314/"
wp_ask wpautoptimize_gzip "Install Autoptimize Gzip Companion Wordpress Plugin ? [y/n]: " "${CMWP_AUTOPTIMIZE_GZIP:-y}" y

if [[ "$wpautoptimize_gzip" = [yY] ]]; then
  WP_AUTOPTIMIZE_GZIP='y'
fi

echo
echo "Google Native LazyLoad Plugin https://wordpress.org/plugins/native-lazyload/"
wp_ask wp_google_lazyload "Install Google Native LazyLoad Plugin ? [y/n]: " "${CMWP_LAZYLOAD:-y}" y

echo
wp_ask setdisplayname "Set custom WP Admin Display Name ? [y/n]: " "$(wp_yn "$CMWP_DISPLAYNAME")"
if [[ "$setdisplayname" = [yY] ]]; then
  wp_ask displayname "Enter Custom WP Admin Display Name: " "$CMWP_DISPLAYNAME"
  WPADMIN_DISPLAYNAME=$displayname
fi
wp_ask wpsubdirinstall "Install Wordpress in subdirectory /blog ? [y/n]: " "$(wp_yn "$CMWP_SUBDIR")"

if [[ "$wpsubdirinstall" = [yY] ]]; then
  SUBDIR_INSTALL=y
  wp_ask wpsubdir_value "Enter subdirectory name i.e. /blog enter = blog ? : " "${CMWP_SUBDIR#/}"
  WPSUBDIR="/$wpsubdir_value"
  SUBDIR_INCLUDE="include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf;"
  NONSUBDIR_INCLUDE=""
elif [[ "$wpsubdirinstall" != [yY] ]]; then
  SUBDIR_INSTALL=n
  WPSUBDIR=""
  SUBDIR_INCLUDE=""
  NONSUBDIR_INCLUDE="include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf;"
fi

wp_ask disableautogen "Disable Auto Generated WP Admin Username / Password ? [y/n]: " "$(wp_yn "$CMWP_ADMINUSER")"
wp_ask disablepwdprotect "Disable wp-login.php password protection ? (less security) [y/n]: " "$([[ "$CMWP_WPLOGIN_PROTECT" = [nN] ]] && echo y || echo n)"

if [[ "$disableautogen" = [yY] ]]; then
  if [ ! -f /usr/sbin/cracklib-check ]; then
    yum -y -q install cracklib
  fi
  echo
  cecho "--------------------------" $boldgreen
  cecho "!! Security Note !!" $boldyellow
  cecho "--------------------------" $boldgreen
  cecho "Please choose a stronger Username/Password Combination" $boldyellow
  echo
  wp_ask WPADMINUSER "Enter desired WP Admin Username: " "$CMWP_ADMINUSER"
  wp_ask WPADMINPASS "Enter desired WP Admin Password: " "$CMWP_ADMINPASS" '' hide

  CHECKWPADMINPASSWD="$(cracklib-check <<<"$WPADMINPASS")"
  okay="$(awk -F': ' '{ print $2}' <<<"$CHECKWPADMINPASSWD")"
  while [[ "$okay" != "OK" ]]; do
    cecho "!! password strength not strong enough !! " $boldyellow
    cecho "!! do not use common dictionary words !! " $boldyellow
    cecho "!! do not use short passwords !! " $boldyellow
    cecho "!! do not use simplistic passwords !! " $boldyellow
    echo
    wp_ask_fail "CMWP_ADMINPASS failed the cracklib-check password strength check"
    read -ep "Re-Enter desired WP Admin Password: " WPADMINPASS || [[ -n "$WPADMINPASS" ]] || site_install_no_input
    CHECKWPADMINPASSWD="$(cracklib-check <<<"$WPADMINPASS")"
    okay="$(awk -F': ' '{ print $2}' <<<"$CHECKWPADMINPASSWD")"
  done
fi

wp_ask WPADMINEMAIL "Enter email address for Admin User for Wordpress Installation: " "$CMWP_EMAIL"

# check if nginx server is compiled with default redis nginx modules, 
# otherwise hide redis cache option if nginx server is missing 
# required redis related nginx modules
CHECKFOR_REDISMODULES=$(nginx -V 2>&1 | grep -Eo 'ngx_http_redis|redis2-nginx-module|ngx_cache_purge|set-misc-nginx-module' | xargs)
if [[ "$(echo $CHECKFOR_REDISMODULES | grep -o 'ngx_cache_purge')" = 'ngx_cache_purge' ]] && [[ "$(echo $CHECKFOR_REDISMODULES | grep -o 'set-misc-nginx-module')" = 'set-misc-nginx-module' ]] && [[ "$(echo $CHECKFOR_REDISMODULES | grep -o 'redis2-nginx-module')" = 'redis2-nginx-module' ]] && [[ "$(echo $CHECKFOR_REDISMODULES | grep -o 'ngx_http_redis')" = 'ngx_http_redis' ]]; then
  redis_ngx_exists='y'
else
  redis_ngx_exists='n'
fi
# fastcgi_cache is opt-in (WP_FASTCGI_CACHE='y'), and its purge location needs ngx_cache_purge
if [[ "$WP_FASTCGI_CACHE" = [yY] && "$(echo $CHECKFOR_REDISMODULES | grep -o 'ngx_cache_purge')" = 'ngx_cache_purge' ]]; then
  fastcgi_ngx_exists='y'
else
  fastcgi_ngx_exists='n'
fi

echo
cecho "Default is to install KeyCDN WP Cache Enabler Plugin" $boldyellow
cecho "as it's more stable and reliable than WP Super Cache." $boldyellow
if [[ "$redis_ngx_exists" = [yY] ]]; then
  cecho "Redis cache may have issues with caching due to long 6hr cache TTL" $boldyellow
else
  cecho "!! Redis cache not available - no redis nginx modules detected !!" $boldyellow
fi
if [[ "$fastcgi_ngx_exists" = [yY] ]]; then
  cecho "Fastcgi_cache (PHP-FPM) will have best performance" $boldyellow
elif [[ "$WP_FASTCGI_CACHE" = [yY] ]]; then
  cecho "!! Fastcgi_cache (PHP-FPM) not available - no ngx_cache_purge nginx module detected !!" $boldyellow
fi
cecho "You can select which caching method to use below:" $boldyellow
echo

cecho "--------------------------------------------------------" $boldyellow
cecho "        Wordpress Caching               " $boldgreen
cecho "--------------------------------------------------------" $boldyellow
select_wpcache_opts=("KeyCDN Cache Enabler")
if [[ "$redis_ngx_exists" = [yY] ]]; then
  select_wpcache_opts+=("Redis Nginx Level Caching")
fi
select_wpcache_opts+=("Wordpress Super Cache")
if [[ "$fastcgi_ngx_exists" = [yY] ]]; then
  select_wpcache_opts+=("Fastcgi_cache (PHP-FPM)")
fi
PS3="--------------------------------------------------------
Enter option [ 1 - ${#select_wpcache_opts[@]} ] "
if wp_noninteractive; then
  case "$CMWP_CACHE" in
    cacheenabler) wpscache='n'; wp_ce_legacy='n' ;;
    cacheenabler-legacy) wpscache='n'; wp_ce_legacy='y' ;;
    supercache) wpscache='y' ;;
    redis)
      [[ "$redis_ngx_exists" = [yY] ]] || wp_ask_fail "CMWP_CACHE=redis needs the redis nginx modules"
      wpscache='redis'
      ;;
    fastcgicache)
      [[ "$fastcgi_ngx_exists" = [yY] ]] || wp_ask_fail "CMWP_CACHE=fastcgicache needs WP_FASTCGI_CACHE='y' and the ngx_cache_purge nginx module"
      wpscache='fastcgicache'
      ;;
  esac
  echo
  echo "cache: $CMWP_CACHE [wpscache=$wpscache]"
  echo
else
select optwp in "${select_wpcache_opts[@]}"; do
case $optwp in
  "KeyCDN Cache Enabler" )
    wpscache='n'
    # CACHE_ENABLER_LEGACY_CACHE='y' picks Cache Enabler 1.4.9
    if [[ "$CACHE_ENABLER_LEGACY_CACHE" = [yY] ]]; then wp_ce_legacy='y'; else wp_ce_legacy='n'; fi
    wpcache_option=$REPLY
    echo
    if [[ "$wp_ce_legacy" = [yY] ]]; then
      echo "you selected option $wpcache_option (KeyCDN Cache Enabler 1.4.9 legacy) [wpscache=$wpscache]"
    else
      echo "you selected option $wpcache_option (KeyCDN Cache Enabler latest) [wpscache=$wpscache]"
    fi
    echo
    break
    ;;
  "Redis Nginx Level Caching" )
    wpscache='redis'
    wpcache_option=$REPLY
    echo
    echo "you selected option $wpcache_option (Redis Nginx Level Cache) [wpscache=$wpscache]"
    echo
    break
    ;;
  "Wordpress Super Cache" )
    wpscache='y'
    wpcache_option=$REPLY
    echo
    echo "you selected option $wpcache_option (Wordpress Super Cache) [wpscache=$wpscache]"
    echo
    break
    ;;
  "Fastcgi_cache (PHP-FPM)" )
    wpscache='fastcgicache'
    wpcache_option=$REPLY
    echo
    echo "you selected option $wpcache_option (Fastcgi_cache PHP-FPM) [wpscache=$wpscache]"
    echo
    break
    ;;
  * )
    echo
    echo "Valid options are 1 - ${#select_wpcache_opts[@]}"
    echo
    ;;
esac
done
fi

while ! wp_email_ok "$WPADMINEMAIL"; do
  echo
  echo "!! make sure email address is valid and typed correctly !!"
  wp_ask_fail "CMWP_EMAIL='$WPADMINEMAIL' is not a valid email address"
  read -ep "Enter email address for Wordpress Installation: " WPADMINEMAIL || [[ -n "$WPADMINEMAIL" ]] || site_install_no_input
  echo
done

if [[ "$PUREFTPD_DISABLED" = [nN] ]]; then
  if [ ! -f /usr/sbin/cracklib-check ]; then
    yum -y -q install cracklib
  fi
  if [ ! -f /usr/bin/pwgen ]; then
    yum -y -q install pwgen
  fi  
  wp_ask ftpuser "Create FTP username for vhost domain (enter username): " "$CMWP_FTPUSER"
  wp_ask autogenpass "Do you want to auto generate FTP password (recommended) [y/n]: " "$([[ -n "$CMWP_FTPPASS" ]] && echo n || echo y)"

  if [[ "$autogenpass" = [yY] ]]; then
    ftppass=$(site_install_ftppass 27)
  else
    wp_ask ftppass "Create FTP password for $ftpuser (enter password): " "$CMWP_FTPPASS" '' hide
  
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
      wp_ask_fail "CMWP_FTPPASS failed the cracklib-check password strength check"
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

dbsetup

# Checking Permissions, making directories, example index.html
umask 027
mkdir -p /home/nginx/domains/$vhostname/{public,private,log,backup}
ngx_logformats
if [[ "$wpsubdirinstall" = [yY] ]]; then
  mkdir -p /home/nginx/domains/$vhostname/public/$wpsubdir_value
fi

if [ ! -f /usr/local/nginx/conf/wpincludes ]; then
  mkdir -p /usr/local/nginx/conf/wpincludes
fi

if [ ! -f "/usr/local/nginx/conf/wpincludes/$vhostname" ]; then
  mkdir -p "/usr/local/nginx/conf/wpincludes/$vhostname"
fi
# the vhost includes these two, and they are written after it
touch "/usr/local/nginx/conf/wpincludes/$vhostname/wpsecure_$vhostname.conf" "/usr/local/nginx/conf/wpincludes/$vhostname/wpsupercache_$vhostname.conf"

if [[ "$PUREFTPD_DISABLED" = [nN] ]]; then
  site_install_ftp
fi

if [[ "$wpsubdirinstall" = [yY] ]]; then
cat > "/home/nginx/domains/$vhostname/public/index.html" <<END
<html>
<head>
<title>$vhostname</title>
</head>
<body>
<p>Welcome to $vhostname. This index.html page can be removed. You have auto installed Wordpress at $vhostname$WPSUBDIR</p>

<p>Useful Centmin Mod info and links to bookmark.</p>

<ul>
  <li>Getting Started Guide - <a href="https://centminmod.com/getstarted.html" target="_blank">https://centminmod.com/getstarted.html</a></li>
  <li>Latest Centmin Mod version - <a href="https://centminmod.com" target="_blank">https://centminmod.com</a></li>
  <li>Centmin Mod FAQ - <a href="https://centminmod.com/faq.html" target="_blank">https://centminmod.com/faq.html</a></li>
  <li>Change Log - <a href="https://centminmod.com/changelog.html" target="_blank">https://centminmod.com/changelog.html</a></li>
  <li>Centmin Mod Community Forum <a href="https://community.centminmod.com/" target="_blank">https://community.centminmod.com/</a></li>
  <li>Centmin Mod Twitter <a href="https://twitter.com/centminmod" target="_blank">https://twitter.com/centminmod</a></li>
  <li>Centmin Mod Facebook Page <a href="https://www.facebook.com/centminmodcom" target="_blank">https://www.facebook.com/centminmodcom</a></li>
</ul>

<p><a href="https://www.digitalocean.com/?refcode=c1cb367108e8" target="_blank">Cheap VPS Hosting at Digitalocean</a></p>

</body>
</html>
END
fi

    cp -R $CUR_DIR/htdocs/custom_errorpages/* /home/nginx/domains/$vhostname/public
umask 022
chown -R nginx:nginx "/home/nginx/domains/$vhostname"
find "/home/nginx/domains/$vhostname" -type d -exec chmod g+s {} \;

if [[ "$disablepwdprotect" != [yY] ]]; then
  # wp-login.php password protection
  if [[ -f /usr/local/nginx/conf/htpasswd.sh && ! -f /home/nginx/domains/$vhostname/htpasswd_wplogin ]]; then
    HTWPLOGINSALT=$(/usr/bin/openssl rand -base64 16 | tr -dc 'a-zA-Z0-9')
    HTWPLOGINSALTB=$(/usr/bin/openssl rand -base64 23 | tr -dc 'a-zA-Z0-9')
    HTWPLOGIN=$RANDOM
    HTWPLOGINB=$RANDOM
    HTUSER="u${HTWPLOGINSALT}x${HTWPLOGIN}"
    HTUSER=$(echo $HTUSER | sed -e 's|\/||g')
    HTPASS="p${HTWPLOGINSALTB}y${HTWPLOGIN}"
    HTPASS=$(echo $HTPASS | sed -e 's|\/||g')
    echo "/usr/local/nginx/conf/htpasswd.sh create /home/nginx/domains/$vhostname/htpasswd_wplogin $HTUSER $HTPASS"
    /usr/local/nginx/conf/htpasswd.sh create /home/nginx/domains/$vhostname/htpasswd_wplogin $HTUSER $HTPASS
  fi
fi

# rate limit setup
WPRATECHECK=$(grep 'zone=xwplogin' /usr/local/nginx/conf/nginx.conf)
WPRATERPCCHECK=$(grep 'zone=xwprpc' /usr/local/nginx/conf/nginx.conf)

if [[ -z "$WPRATERPCCHECK" ]]; then
  sed -i 's/http {/http { \nlimit_req_zone $binary_remote_addr zone=xwprpc:10m rate=30r\/s;\n/g' /usr/local/nginx/conf/nginx.conf
fi

if [[ -z "$WPRATECHECK" ]]; then
  sed -i 's/http {/http { \nlimit_req_zone $binary_remote_addr zone=xwplogin:10m rate=40r\/m;\n/g' /usr/local/nginx/conf/nginx.conf
fi

################################################################################
# create wp super cache's included php config file php-wpsc.conf
\cp -f /usr/local/nginx/conf/php.conf /usr/local/nginx/conf/php-wpsc.conf
sed -i "s|fastcgi_param  SERVER_NAME        \$server_name;|fastcgi_param  SERVER_NAME        \$http_host;|" /usr/local/nginx/conf/php-wpsc.conf

if [[ "$wpscache" = 'fastcgicache' ]]; then
################################################################################
# create fastcgi_cache included files

# create separate fastcgi_cache storage directories per nginx vhostname
fastcgicache_name=$(echo $vhostname | sed -e 's|\.||g' -e 's|\-||g')
mkdir -p /home/fastcgicache_wp/${fastcgicache_name}
chown -R nginx: /home/fastcgicache_wp/${fastcgicache_name}
chmod 1777 /home/fastcgicache_wp/${fastcgicache_name}

cat > "/usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf"<<FCC
# Block nginx-help log from public viewing
location ~* /wp-content/uploads/nginx-helper/ { deny all; }

# fastcgi_cache
set \$no_wpfastcgicache 0;

# POST requests and urls with a query string should always go to PHP
if (\$request_method = POST) {
  set \$no_wpfastcgicache 1;
  set \$skip_reason "\${skip_reason}-POST";
}

if (\$query_string != "") {
  set \$no_wpfastcgicache 1;
  set \$skip_reason "\${skip_reason}-QueryString";
}

if (\$wpfcgi_request_nocache) {
  set \$skip_reason "\${skip_reason}-XMLHttpRequest";
}

if (\$wpfcgi_nocachecookie) {
  set \$skip_reason "\${skip_reason}-Cookie";
}

if (\$wpfcgi_nocacheuri) {
  set \$skip_reason "\${skip_reason}-URI";
}

if (\$arg_preview) {   
  set \$no_wpfastcgicache 1;
  set \$skip_reason "\${skip_reason}-Preview";
}  

# exclude mobile devices from redis caching
if (\$wpfcgi_cache_mobile = 1) { set \$no_wpfastcgicache 1; }

# bypass cache for woocommerce
if (\$arg_add-to-cart != "") { set \$no_wpfastcgicache 1; set \$skip_reason "\${skip_reason}-Woocommerce"; }
if (\$arg_wc-api != "") { set \$no_wpfastcgicache 1; set \$skip_reason "\${skip_reason}-Woocommerce"; }

## bypass cache for empty woocommerce carts
#if (\$cookie_woocommerce_items_in_cart != "0") { 
#  set \$no_wpfastcgicache 1;
#  set \$skip_reason "\${skip_reason}-Woocommerce";
#}

# Add trailing slash to */wp-admin requests.
rewrite /wp-admin\$ \$scheme://\$host\$uri/ permanent;

# a query made only of tracking parameters such as fbclid, gclid or utm_source gets a 302
# redirect to the url without its query string: \$wpfcgi_ignorearg map in
# /usr/local/nginx/conf/wpfastcgi_cache_map.conf
if (\$wpfcgi_ignorearg) {
  rewrite ^ \$uri? redirect;
}

# Centmin Mod Nginx has nginx_cache_purge module
# added https://centminmod.com/nginx.html
    location ~ /purge(/.*) {
    fastcgi_cache_purge $fastcgicache_name "\$scheme\$request_method\$host\$1";
    return 200;
    allow 127.0.0.1;
    deny all;
}
FCC

fastcgicache_zonesetup
# cat >> "/usr/local/nginx/conf/wpfastcgi_cache_path_includes.conf"<<FCD
# fastcgi_cache_path  /home/fastcgicache_wp/${fastcgicache_name} levels=1:2 keys_zone=$fastcgicache_name:30m inactive=1h max_size=60m loader_files=1000 loader_threshold=2000;
# FCD

cat > "/usr/local/nginx/conf/wpfastcgi_cache_map.conf"<<FCD
upstream wpfcgi_cache_php {
  zone upstream_wpfcgicache 64k;
  keepalive 4;
  #least_conn;
  server 127.0.0.1:9000;
}

map \$http_x_requested_with \$wpfcgi_request_nocache {
    default        0;
    XMLHttpRequest 1;
}

map \$http_user_agent \$wpfcgi_cache_mobile {
    default                                      0;
    include /usr/local/nginx/conf/wpfastcgi_cache_map_include_mobile.conf;
    ~*(iPad|iPhone|Android|IEMobile|Blackberry)  1;
    "~*Firefox.*Mobile"                          1;
    "~*ipod.*mobile"                             1;
    "~*Opera\ Mini"                              1;
    "~*Opera\ Mobile"                            1;
    "~*Mobile"                                   1;
    "~*Tablet"                                   1;
    "~*Kindle"                                   1;
    "~*Windows\ Phone"                           1;
}

map \$http_cookie \$wpfcgi_nocachecookie {
     default                                0;
     include /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocachecookie.conf;
    ~*[a-z0-9]+_items_in_cart                1;
    ~*amazon_Login_state_cache               1;
    ~*comment_author                         1;
    ~*comment_author_email_                  1;
    ~*edd_items_in_cart                      1;
    ~*ips4_IPSSessionFront                   1;
    ~*ips4_member_id                         1;
    ~*joomla_                                1;
    ~*joomla_[a-zA-Z0-9_]+                   1;
    ~*member_id                              1;
    ~*no_cache                               1;
    ~*nocache                                1;
    ~*PHPSESSID                              1;
    ~*PrestaShop-[a-zA-Z0-9]+                1;
    ~*sid_admin_                             1;
    ~*sid_admin_                             1;
    ~*sid_customer_                          1;
    ~*sid_customer_                          1;
    ~*wc_session_cookie_HASH                 1;
    ~*woocommerce_                           1;
    ~*wordpress_                             1;
    ~*wp-postpass                            1;
    ~*wp_woocommerce_                        1;
    ~*wp_woocommerce_session_[a-zA-Z0-9]+    1;
    ~*wptouch_switch_toggle                  1;
    ~*xf_dbtech_security_session             1;
    ~*xf_fbUid                               1;
    ~*xf_logged_in                           1;
    ~*xf_style_id                            1;
    ~*xf_tfa_trust                           1;
    ~*xf_user                                1;
    ~*wc-api                                 1;
}

map \$request_uri \$wpfcgi_nocacheuri {
    default                          0;
    include /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocacheuri.conf;
    ~*magento_admin                  1;
    ~*magento_login                  1;
    ~^(.*sitemap.*\.xml)             1;
    ~^/(admin.php)\$                 1;
    ~^/(cron.php)\$                  1;
    ~^/(deferred.php)\$              1;
    ~^/(pstat.php)\$                 1;
    ~^/add-to-cart=                  1;
    ~^/addons                        1;
    ~^/admin                         1;
    ~^/administrator                 1;
    ~^/backend                       1;
    ~^/captcha                       1;
    ~^/cart/                         1;
    ~^/checkout/                     1;
    ~^/component/banners             1;
    ~^/component/contact             1;
    ~^/component/mailto              1;
    ~^/component/socialconnect       1;
    ~^/component/user                1;
    ~^/component/users               1;
    ~^/customer                      1;
    ~^/customer-dashboard/           1;
    ~^/dispatch=checkout.cart        1;
    ~^/dispatch=checkout.checkout    1;
    ~^/feed/                         1;
    ~^/login                         1;
    ~^/login.php                     1;
    ~^/lost-password                 1;
    ~^/munin                         1;
    ~^/my-account/                   1;
    ~^/ngx_pagespeed_beacon          1;
    ~^/register                      1;
    ~^/shop/checkout/                1;
    ~^/signin                        1;
    ~^/signup                        1;
    ~^/store/checkout/               1;
    ~^/two-step                      1;
    ~^/ucp.php                       1;
    ~^/validate-field                1;
    ~^/wc-api=                       1;
    ~^/wp-admin/                     1;
    ~^/wp-comments-popup.php         1;
    ~^/(?:[^/?]+/)*wp-json(?:/|[?]|\$) 1;
    ~^/(?:[^/?]+/)*[.]well-known/oauth-(?:protected-resource|authorization-server)(?:[?]|\$) 1;
    ~^/wp-links-opml.php             1;
    ~^/wp-locations.php              1;
    ~^/wp-login.php                  1;
    ~^/wp-mail.php                   1;
    ~^/wp-register.php               1;
    ~^/xmlrpc.php                    1;
}

# 1 only when every query parameter is a tracking parameter: such a query gets a 302 redirect
# to the url without its query string. Same list as the \$q_ignorearg map in
# /usr/local/nginx/conf/wpcacheenabler_map.conf
map \$args \$wpfcgi_ignorearg {
  default 0;
  "~^(?:(?:fbclid|ref|mc_(?:cid|eid)|utm_(?:source|medium|campaign|term|content|expid)|gclid|fb_(?:action_ids|action_types|source)|age-verified|usqp|cn-reloaded|_ga|_ke)(?:=[^&]*)?(?:&|\$))+\$" 1;
}

map \$remote_addr \$fastcgi_debug {
  default 0;
  include /usr/local/nginx/conf/wpfastcgi_cache_map_debug.conf;
  # YOUR_ISP_IP_ADDR 1;
}
FCD

echo "touch /usr/local/nginx/conf/wpfastcgi_cache_map_debug.conf"
touch /usr/local/nginx/conf/wpfastcgi_cache_map_debug.conf
if [ -s /usr/local/nginx/conf/wpfastcgi_cache_map_debug.conf ]; then
  echo "# example format for allowing specific IPs to view fastcgi_cache related headers" >> /usr/local/nginx/conf/wpfastcgi_cache_map_debug.conf
  echo "#YOURISP_IPADDRESS   1;" >> /usr/local/nginx/conf/wpfastcgi_cache_map_debug.conf
  echo "#YOURSERVER_IPADDRESS 1;" >> /usr/local/nginx/conf/wpfastcgi_cache_map_debug.conf
fi

echo "touch /usr/local/nginx/conf/wpfastcgi_cache_map_include_mobile.conf"
touch /usr/local/nginx/conf/wpfastcgi_cache_map_include_mobile.conf
if [ -s /usr/local/nginx/conf/wpfastcgi_cache_map_include_mobile.conf ]; then
  echo "# example format to specify HTTP User Agents which bypass fastcgi_cache" >> /usr/local/nginx/conf/wpfastcgi_cache_map_include_mobile.conf
  echo "# "~*Opera\ Mobile"    1;" >> /usr/local/nginx/conf/wpfastcgi_cache_map_include_mobile.conf
fi

echo "touch /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocachecookie.conf"
touch /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocachecookie.conf
if [ -s /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocachecookie.conf ]; then
  echo "# example format to specify cookie names which bypass fastcgi_cache" >> /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocachecookie.conf
  echo "# ~*cookiename    1;" >> /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocachecookie.conf
fi

echo "touch /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocacheuri.conf"
touch /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocacheuri.conf
if [ -s /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocacheuri.conf ]; then
  echo "# example format to specify which urls bypass fastcgi_cache" >> /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocacheuri.conf
  echo "# ~^/privatedir     1;" >> /usr/local/nginx/conf/wpfastcgi_cache_map_include_nocacheuri.conf
fi

WPFASTCGICACHEPATH_INCLUDECHECK=$(grep '/usr/local/nginx/conf/wpfastcgi_cache_path_includes.conf' /usr/local/nginx/conf/nginx.conf)
  if [[ -z "$WPFASTCGICACHEPATH_INCLUDECHECK" ]]; then
    echo
    echo "include file /usr/local/nginx/conf/wpfastcgi_cache_path_includes.conf add to nginx.conf"
      sed -i 's|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;\ninclude \/usr\/local\/nginx\/conf\/wpfastcgi_cache_path_includes.conf;|g' /usr/local/nginx/conf/nginx.conf
  fi

WPFASTCGICACHEMAP_INCLUDECHECK=$(grep '/usr/local/nginx/conf/wpfastcgi_cache_map.conf' /usr/local/nginx/conf/nginx.conf)
  if [[ -z "$WPFASTCGICACHEMAP_INCLUDECHECK" ]]; then
    echo
    echo "include file /usr/local/nginx/conf/wpfastcgi_cache_map.conf add to nginx.conf"
      sed -i 's|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;\ninclude \/usr\/local\/nginx\/conf\/wpfastcgi_cache_map.conf;|g' /usr/local/nginx/conf/nginx.conf
  fi

fi # wpscache=fastcgicache

################################################################################
# create wp enable enabler included files https://community.centminmod.com/posts/21220/

wp_ce_include_write

cat > "/usr/local/nginx/conf/wpcacheenabler_map.conf"<<HFB
map \$http_user_agent \$cmwpcache_device {
    default                                     'desktop';
    ~*(iPad|iPhone|Android|IEMobile|Blackberry) 'mobile';
    "~*Firefox.*Mobile"                         'mobile';
    "~*ipod.*mobile"                            'mobile';
    "~*Opera\ Mini"                             'mobile';
    "~*Opera\ Mobile"                           'mobile';
    "~*Mobile"                                  'mobile';
    "~*Tablet"                                  'mobile';
    "~*Kindle"                                  'mobile';
    "~*Windows\ Phone"                          'mobile';
}

# 1 only when every query parameter is a tracking parameter, so nginx never serves the cached
# page for a query such as ?s=refund or ?utm_source=x&page=2. Same list and case as the
# Cache Enabler excluded_query_strings regex set by menu 22.
map \$args \$q_ignorearg {
  default 0;
  "~^(?:(?:fbclid|ref|mc_(?:cid|eid)|utm_(?:source|medium|campaign|term|content|expid)|gclid|fb_(?:action_ids|action_types|source)|age-verified|usqp|cn-reloaded|_ga|_ke)(?:=[^&]*)?(?:&|\$))+\$" 1;
}
HFB

WPCACHEENABLERMAP_INCLUDECHECK=$(grep '/usr/local/nginx/conf/wpcacheenabler_map.conf' /usr/local/nginx/conf/nginx.conf)
  if [[ -z "$WPCACHEENABLERMAP_INCLUDECHECK" ]]; then
    echo
    echo "include file /usr/local/nginx/conf/wpcacheenabler_map.conf add to nginx.conf"
      sed -i 's|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;\ninclude \/usr\/local\/nginx\/conf\/wpcacheenabler_map.conf;|g' /usr/local/nginx/conf/nginx.conf
  fi

if [[ "$wpscache" = 'fastcgicache' ]]; then
################################################################################
# create nginx level fastcgi_cache included php config file php-fastcgicache.conf

cat > "/usr/local/nginx/conf/wpincludes/${vhostname}/php-fastcgicache.conf"<<HFF
location ~ [^/]\.php(/|\$) {
  include /usr/local/nginx/conf/503include-only.conf;
    fastcgi_split_path_info ^(.+?\.php)(/.*)\$;
    if (!-f \$document_root\$fastcgi_script_name) {
        return 404;
    }

    fastcgi_pass    wpfcgi_cache_php;
    keepalive_requests 200;
    #fastcgi_pass   127.0.0.1:9000;
    #fastcgi_pass   unix:${PHP_PID_PATHDIR}/php-fpm.sock;
    fastcgi_index  index.php;
    #fastcgi_param  SCRIPT_FILENAME  \$document_root\$fastcgi_script_name;
    fastcgi_param  SCRIPT_FILENAME    \$request_filename;
    #fastcgi_param PHP_ADMIN_VALUE open_basedir=\$document_root/:/usr/local/lib/php/:/tmp/;

### fastcgi_cache start ###

    #set \$wpfcgi_wosession "";
    #if (\$http_cookie ~* "wp_woocommerce_session_[^=]*=([^%]+)%7C") {
    #  set \$wpfcgi_wosession wp_woocommerce_session_\$1;
    #}
    #if (\$no_wpfastcgicache = 0 ) {
    #  more_clear_headers "Set-Cookie*";
    #  set \$wpfcgi_wosession "";
    #}

fastcgi_cache_methods GET;
fastcgi_cache_key       "\$scheme\$request_method\$host\$request_uri\$normalized_encoding";
#fastcgi_cache_key       "\$scheme\$request_method\$host\$request_uri\$normalized_encoding\$wpfcgi_wosession";
fastcgi_cache_lock         on;
# off by default: TCP PHP-FPM stalled ~45 ms per request with it on, and it is
# the precondition for PHP CVE-2026-129289 (PHP-FPM request smuggling)
#fastcgi_keep_conn          on;
fastcgi_cache_lock_age     5s;
fastcgi_cache_lock_timeout 5s;
fastcgi_cache_use_stale    error timeout invalid_header updating http_500;
# Set-Cookie is not ignored: a response that sets a cookie is never cached,
# so one visitor's cookie (a plugin session, for example) can't be replayed
# to others from the cache
fastcgi_ignore_headers     Cache-Control Expires;
fastcgi_cache              $fastcgicache_name;
fastcgi_no_cache           \$no_wpfastcgicache \$wpfcgi_nocachecookie \$wpfcgi_nocacheuri \$wpfcgi_request_nocache \$http_authorization;
fastcgi_cache_bypass       \$no_wpfastcgicache \$wpfcgi_nocachecookie \$wpfcgi_nocacheuri \$wpfcgi_request_nocache \$http_authorization;
fastcgi_cache_valid        200 15m;
fastcgi_cache_valid        301 302 15m;
fastcgi_cache_valid        303 304 15m;
fastcgi_cache_valid        404 1m;
#add_header X-Fpm-Cache    \$upstream_cache_status;
if (\$fastcgi_debug) {
 # https://nginx.org/en/docs/http/ngx_http_upstream_module.html#variables
 add_header X-Processing-Time \$request_time always;
 add_header X-Request-ID      \$request_id always;
 add_header X-FpmCache        \$upstream_cache_status;
 add_header X-FpmCache-Skip   \$skip_reason;
 add_header X-FpmCache-Upstream-Connect  \$upstream_connect_time;
  add_header X-FpmCache-Upstream-Response \$upstream_response_time;
}
### fastcgi_cache end ###

# might shave 200+ ms off PHP requests
# which don't pass on a content length header
# slightly faster page response time at the
# expense of throughput / scalability
#sendfile on;
#tcp_nopush off;
#keepalive_requests 0;

fastcgi_connect_timeout 360s;
fastcgi_send_timeout 360s;
fastcgi_read_timeout 360s;
fastcgi_buffer_size 32k;
fastcgi_buffers 512 32k;
fastcgi_busy_buffers_size 1m;
fastcgi_temp_file_write_size 4m;
fastcgi_max_temp_file_size 4m;
fastcgi_intercept_errors off;

# next 3 lines when uncommented / enabled
# allow Nginx to handle uploads which then 
# passes back the completed upload to PHP
#fastcgi_pass_request_body off;
#client_body_in_file_only clean;
#fastcgi_param  REQUEST_BODY_FILE  \$request_body_file;

#new .04+ map method
fastcgi_param HTTPS \$server_https;

# comment out PATH_TRANSLATED line if /usr/local/lib/php.ini sets following:
# cgi.fix_pathinfo=0 
# as of centminmod v1.2.3-eva2000.01 default is set to cgi.fix_pathinfo=1

fastcgi_param  PATH_INFO          \$fastcgi_path_info;
fastcgi_param  PATH_TRANSLATED    \$document_root\$fastcgi_path_info;

fastcgi_param  QUERY_STRING       \$query_string;
fastcgi_param  REQUEST_METHOD     \$request_method;
fastcgi_param  CONTENT_TYPE       \$content_type;
fastcgi_param  CONTENT_LENGTH     \$content_length;

fastcgi_param  SCRIPT_NAME        \$fastcgi_script_name;
fastcgi_param  REQUEST_URI        \$request_uri;
fastcgi_param  DOCUMENT_URI       \$document_uri;
fastcgi_param  DOCUMENT_ROOT      \$document_root;
fastcgi_param  SERVER_PROTOCOL    \$server_protocol;
fastcgi_param  REQUEST_SCHEME     \$scheme;
fastcgi_param  HTTPS              \$https if_not_empty;
fastcgi_param  HTTP_PROXY         "";

fastcgi_param  GATEWAY_INTERFACE  CGI/1.1;
fastcgi_param  SERVER_SOFTWARE    nginx/\$nginx_version;

fastcgi_param  REMOTE_ADDR        \$remote_addr;
fastcgi_param  REMOTE_PORT        \$remote_port;
fastcgi_param  SERVER_ADDR        \$server_addr;
fastcgi_param  SERVER_PORT        \$server_port;
fastcgi_param  SERVER_NAME        \$server_name;

# Set php-fpm geoip variables
fastcgi_param GEOIP_COUNTRY_CODE \$geoip_country_code;
fastcgi_param GEOIP_COUNTRY_CODE3 \$geoip_country_code3;
fastcgi_param GEOIP_COUNTRY_NAME \$geoip_country_name;
fastcgi_param GEOIP_CITY_COUNTRY_CODE \$geoip_city_country_code;
fastcgi_param GEOIP_CITY_COUNTRY_CODE3 \$geoip_city_country_code3;
fastcgi_param GEOIP_CITY_COUNTRY_NAME \$geoip_city_country_name;
fastcgi_param GEOIP_REGION \$geoip_region;
fastcgi_param GEOIP_CITY \$geoip_city;
fastcgi_param GEOIP_POSTAL_CODE \$geoip_postal_code;
fastcgi_param GEOIP_CITY_CONTINENT_CODE \$geoip_city_continent_code;
fastcgi_param GEOIP_LATITUDE \$geoip_latitude;
fastcgi_param GEOIP_LONGITUDE \$geoip_longitude;

# PHP only, required if PHP was built with --enable-force-cgi-redirect
fastcgi_param  REDIRECT_STATUS    200;

                   }
HFF
fi # wpscache=fastcgicache

################################################################################
# create nginx level redis cache included php config file php-rediscache.conf
# https://community.centminmod.com/posts/18828/
# \cp -f /usr/local/nginx/conf/php.conf /usr/local/nginx/conf/php-rediscache.conf

cat > "/usr/local/nginx/conf/php-rediscache.conf"<<HFF
location ~ [^/]\.php(/|\$) {
  include /usr/local/nginx/conf/503include-only.conf;
    fastcgi_split_path_info ^(.+?\.php)(/.*)\$;
    if (!-f \$document_root\$fastcgi_script_name) {
        return 404;
    }

    set \$key "nginx-cache:\$scheme\$request_method\$host\$request_uri\$normalized_encoding";
    srcache_fetch_skip \$skip_cache;
    srcache_store_skip \$skip_cache;
    srcache_response_cache_control off;
    set_escape_uri \$escaped_key \$key;
    srcache_fetch GET /redis-fetch \$key;
    srcache_store PUT /redis-store key=\$escaped_key;
    more_set_headers 'X-Cache \$srcache_fetch_status';
    more_set_headers 'X-Cache-2 \$srcache_store_status';

    fastcgi_pass   127.0.0.1:9000;
    #fastcgi_pass   unix:${PHP_PID_PATHDIR}/php-fpm.sock;
    fastcgi_index  index.php;
    #fastcgi_param  SCRIPT_FILENAME  \$document_root\$fastcgi_script_name;
    fastcgi_param  SCRIPT_FILENAME    \$request_filename;
    #fastcgi_param PHP_ADMIN_VALUE open_basedir=\$document_root/:/usr/local/lib/php/:/tmp/;

# might shave 200+ ms off PHP requests
# which don't pass on a content length header
# slightly faster page response time at the
# expense of throughput / scalability
#sendfile on;
#tcp_nopush off;
#keepalive_requests 0;

fastcgi_connect_timeout 360s;
fastcgi_send_timeout 360s;
fastcgi_read_timeout 360s;
fastcgi_buffer_size 32k;
fastcgi_buffers 512 32k;
fastcgi_busy_buffers_size 1m;
fastcgi_temp_file_write_size 4m;
fastcgi_max_temp_file_size 4m;
fastcgi_intercept_errors off;

# next 3 lines when uncommented / enabled
# allow Nginx to handle uploads which then 
# passes back the completed upload to PHP
#fastcgi_pass_request_body off;
#client_body_in_file_only clean;
#fastcgi_param  REQUEST_BODY_FILE  \$request_body_file;

#new .04+ map method
fastcgi_param HTTPS \$server_https;

# comment out PATH_TRANSLATED line if /usr/local/lib/php.ini sets following:
# cgi.fix_pathinfo=0 
# as of centminmod v1.2.3-eva2000.01 default is set to cgi.fix_pathinfo=1

fastcgi_param  PATH_INFO          \$fastcgi_path_info;
fastcgi_param  PATH_TRANSLATED    \$document_root\$fastcgi_path_info;

fastcgi_param  QUERY_STRING       \$query_string;
fastcgi_param  REQUEST_METHOD     \$request_method;
fastcgi_param  CONTENT_TYPE       \$content_type;
fastcgi_param  CONTENT_LENGTH     \$content_length;

fastcgi_param  SCRIPT_NAME        \$fastcgi_script_name;
fastcgi_param  REQUEST_URI        \$request_uri;
fastcgi_param  DOCUMENT_URI       \$document_uri;
fastcgi_param  DOCUMENT_ROOT      \$document_root;
fastcgi_param  SERVER_PROTOCOL    \$server_protocol;
fastcgi_param  REQUEST_SCHEME     \$scheme;
fastcgi_param  HTTPS              \$https if_not_empty;
fastcgi_param  HTTP_PROXY         "";

fastcgi_param  GATEWAY_INTERFACE  CGI/1.1;
fastcgi_param  SERVER_SOFTWARE    nginx/\$nginx_version;

fastcgi_param  REMOTE_ADDR        \$remote_addr;
fastcgi_param  REMOTE_PORT        \$remote_port;
fastcgi_param  SERVER_ADDR        \$server_addr;
fastcgi_param  SERVER_PORT        \$server_port;
fastcgi_param  SERVER_NAME        \$server_name;

# Set php-fpm geoip variables
fastcgi_param GEOIP_COUNTRY_CODE \$geoip_country_code;
fastcgi_param GEOIP_COUNTRY_CODE3 \$geoip_country_code3;
fastcgi_param GEOIP_COUNTRY_NAME \$geoip_country_name;
fastcgi_param GEOIP_CITY_COUNTRY_CODE \$geoip_city_country_code;
fastcgi_param GEOIP_CITY_COUNTRY_CODE3 \$geoip_city_country_code3;
fastcgi_param GEOIP_CITY_COUNTRY_NAME \$geoip_city_country_name;
fastcgi_param GEOIP_REGION \$geoip_region;
fastcgi_param GEOIP_CITY \$geoip_city;
fastcgi_param GEOIP_POSTAL_CODE \$geoip_postal_code;
fastcgi_param GEOIP_CITY_CONTINENT_CODE \$geoip_city_continent_code;
fastcgi_param GEOIP_LATITUDE \$geoip_latitude;
fastcgi_param GEOIP_LONGITUDE \$geoip_longitude;

# PHP only, required if PHP was built with --enable-force-cgi-redirect
fastcgi_param  REDIRECT_STATUS    200;

                   }
HFF

cat > "/usr/local/nginx/conf/php-rediscache-shortttl.conf"<<HFI
location ~ [^/]\.php(/|\$) {
  include /usr/local/nginx/conf/503include-only.conf;
    fastcgi_split_path_info ^(.+?\.php)(/.*)\$;
    if (!-f \$document_root\$fastcgi_script_name) {
        return 404;
    }

    set \$key "nginx-cache:\$scheme\$request_method\$host\$request_uri\$normalized_encoding";
    srcache_fetch_skip \$skip_cache;
    srcache_store_skip \$skip_cache;
    srcache_response_cache_control off;
    set_escape_uri \$escaped_key \$key;
    srcache_fetch GET /redis-fetch \$key;
    srcache_store PUT /redis-store-shortttl key=\$escaped_key;
    more_set_headers 'X-Cache \$srcache_fetch_status';
    more_set_headers 'X-Cache-2 \$srcache_store_status';

    fastcgi_pass   127.0.0.1:9000;
    #fastcgi_pass   unix:${PHP_PID_PATHDIR}/php-fpm.sock;
    fastcgi_index  index.php;
    #fastcgi_param  SCRIPT_FILENAME  \$document_root\$fastcgi_script_name;
    fastcgi_param  SCRIPT_FILENAME    \$request_filename;
    #fastcgi_param PHP_ADMIN_VALUE open_basedir=\$document_root/:/usr/local/lib/php/:/tmp/;

# might shave 200+ ms off PHP requests
# which don't pass on a content length header
# slightly faster page response time at the
# expense of throughput / scalability
#sendfile on;
#tcp_nopush off;
#keepalive_requests 0;

fastcgi_connect_timeout 360s;
fastcgi_send_timeout 360s;
fastcgi_read_timeout 360s;
fastcgi_buffer_size 32k;
fastcgi_buffers 512 32k;
fastcgi_busy_buffers_size 1m;
fastcgi_temp_file_write_size 4m;
fastcgi_max_temp_file_size 4m;
fastcgi_intercept_errors off;

# next 3 lines when uncommented / enabled
# allow Nginx to handle uploads which then 
# passes back the completed upload to PHP
#fastcgi_pass_request_body off;
#client_body_in_file_only clean;
#fastcgi_param  REQUEST_BODY_FILE  \$request_body_file;

#new .04+ map method
fastcgi_param HTTPS \$server_https;

# comment out PATH_TRANSLATED line if /usr/local/lib/php.ini sets following:
# cgi.fix_pathinfo=0 
# as of centminmod v1.2.3-eva2000.01 default is set to cgi.fix_pathinfo=1

fastcgi_param  PATH_INFO          \$fastcgi_path_info;
fastcgi_param  PATH_TRANSLATED    \$document_root\$fastcgi_path_info;

fastcgi_param  QUERY_STRING       \$query_string;
fastcgi_param  REQUEST_METHOD     \$request_method;
fastcgi_param  CONTENT_TYPE       \$content_type;
fastcgi_param  CONTENT_LENGTH     \$content_length;

fastcgi_param  SCRIPT_NAME        \$fastcgi_script_name;
fastcgi_param  REQUEST_URI        \$request_uri;
fastcgi_param  DOCUMENT_URI       \$document_uri;
fastcgi_param  DOCUMENT_ROOT      \$document_root;
fastcgi_param  SERVER_PROTOCOL    \$server_protocol;
fastcgi_param  REQUEST_SCHEME     \$scheme;
fastcgi_param  HTTPS              \$https if_not_empty;
fastcgi_param  HTTP_PROXY         "";

fastcgi_param  GATEWAY_INTERFACE  CGI/1.1;
fastcgi_param  SERVER_SOFTWARE    nginx/\$nginx_version;

fastcgi_param  REMOTE_ADDR        \$remote_addr;
fastcgi_param  REMOTE_PORT        \$remote_port;
fastcgi_param  SERVER_ADDR        \$server_addr;
fastcgi_param  SERVER_PORT        \$server_port;
fastcgi_param  SERVER_NAME        \$server_name;

# Set php-fpm geoip variables
fastcgi_param GEOIP_COUNTRY_CODE \$geoip_country_code;
fastcgi_param GEOIP_COUNTRY_CODE3 \$geoip_country_code3;
fastcgi_param GEOIP_COUNTRY_NAME \$geoip_country_name;
fastcgi_param GEOIP_CITY_COUNTRY_CODE \$geoip_city_country_code;
fastcgi_param GEOIP_CITY_COUNTRY_CODE3 \$geoip_city_country_code3;
fastcgi_param GEOIP_CITY_COUNTRY_NAME \$geoip_city_country_name;
fastcgi_param GEOIP_REGION \$geoip_region;
fastcgi_param GEOIP_CITY \$geoip_city;
fastcgi_param GEOIP_POSTAL_CODE \$geoip_postal_code;
fastcgi_param GEOIP_CITY_CONTINENT_CODE \$geoip_city_continent_code;
fastcgi_param GEOIP_LATITUDE \$geoip_latitude;
fastcgi_param GEOIP_LONGITUDE \$geoip_longitude;

# PHP only, required if PHP was built with --enable-force-cgi-redirect
fastcgi_param  REDIRECT_STATUS    200;

                   }
HFI

################################################################################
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

# main non-ssl vhost at yourdomain.com.conf for Wordpress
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

  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf;
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf;
  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf;
  # https://community.centminmod.com/posts/18828/
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf;  

  location /$wpsubdir_value {
  include /usr/local/nginx/conf/503include-only.conf;
  $SUBDIR_INCLUDE

  # Enables directory listings when index file not found
  #autoindex  on;

  # for wordpress super cache plugin
  try_files /wp-content/cache/supercache/\$http_host/\$cache_uri/index.html \$uri \$uri/ ${WPSUBDIR}/index.php?q=\$uri&\$args;

  # for wp cache enabler plugin
  #try_files \$cache_enabler_uri_webp \$cache_enabler_uri \$uri \$uri/ \$custom_subdir/index.php?\$args;
  #open_file_cache off;

  # Wordpress Permalinks
  #try_files \$uri \$uri/ ${WPSUBDIR}/index.php?q=\$uri&\$args;  

  # Nginx level redis Wordpress
  # https://community.centminmod.com/posts/18828/
  #try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;

  }

location ~* ${WPSUBDIR}/(wp-login\.php) {
    limit_req zone=xwplogin burst=1 nodelay;
    #limit_conn xwpconlimit 30;
    auth_basic "Private";
    auth_basic_user_file /home/nginx/domains/$vhostname/htpasswd_wplogin;    
    include /usr/local/nginx/conf/php-wpsc.conf;
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/(xmlrpc\.php) {
    limit_req zone=xwprpc burst=45 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    # https://jetpack.com/support/how-to-add-jetpack-ips-allowlist/
    include /usr/local/nginx/conf/jetpack_whitelist_ip.conf;
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/wp-admin/(load-scripts\.php) {
    limit_req zone=xwprpc burst=5 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/wp-admin/(load-styles\.php) {
    limit_req zone=xwprpc burst=5 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

  $NONSUBDIR_INCLUDE
  include /usr/local/nginx/conf/php-wpsc.conf;
  ${MULTIPHP_INCLUDES}
  # https://community.centminmod.com/posts/18828/
  #include /usr/local/nginx/conf/php-rediscache.conf;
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
#   server_name ${vhostname} www.${vhostname};
#    return 302 https://\$server_name\$request_uri;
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

  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf;
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf;
  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf;
  # https://community.centminmod.com/posts/18828/
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf;  

  location /$wpsubdir_value {
  include /usr/local/nginx/conf/503include-only.conf;
  $SUBDIR_INCLUDE

  # Enables directory listings when index file not found
  #autoindex  on;

  # for wordpress super cache plugin
  try_files /wp-content/cache/supercache/\$http_host/\$cache_uri/index.html \$uri \$uri/ ${WPSUBDIR}/index.php?q=\$uri&\$args;

  # for wp cache enabler plugin
  #try_files \$cache_enabler_uri_webp \$cache_enabler_uri \$uri \$uri/ \$custom_subdir/index.php?\$args;  
  #open_file_cache off;

  # Wordpress Permalinks
  #try_files \$uri \$uri/ ${WPSUBDIR}/index.php?q=\$uri&\$args; 

  # Nginx level redis Wordpress
  # https://community.centminmod.com/posts/18828/
  #try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;

  }

location ~* ${WPSUBDIR}/(wp-login\.php) {
    limit_req zone=xwplogin burst=1 nodelay;
    #limit_conn xwpconlimit 30;
    auth_basic "Private";
    auth_basic_user_file /home/nginx/domains/$vhostname/htpasswd_wplogin;    
    include /usr/local/nginx/conf/php-wpsc.conf;
    ${MULTIPHP_INCLUDES}
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/(xmlrpc\.php) {
    limit_req zone=xwprpc burst=45 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    # https://jetpack.com/support/how-to-add-jetpack-ips-allowlist/
    include /usr/local/nginx/conf/jetpack_whitelist_ip.conf;
    ${MULTIPHP_INCLUDES}
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/wp-admin/(load-scripts\.php) {
    limit_req zone=xwprpc burst=5 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    ${MULTIPHP_INCLUDES}
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/wp-admin/(load-styles\.php) {
    limit_req zone=xwprpc burst=5 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    ${MULTIPHP_INCLUDES}
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

  $NONSUBDIR_INCLUDE
  include /usr/local/nginx/conf/php-wpsc.conf;
  ${MULTIPHP_INCLUDES}
  # https://community.centminmod.com/posts/18828/
  #include /usr/local/nginx/conf/php-rediscache.conf;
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

  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf;
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf;
  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf;
  # https://community.centminmod.com/posts/18828/
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf;  

  location /$wpsubdir_value {
  include /usr/local/nginx/conf/503include-only.conf;
  $SUBDIR_INCLUDE

  # Enables directory listings when index file not found
  #autoindex  on;

  # for wordpress super cache plugin
  try_files /wp-content/cache/supercache/\$http_host/\$cache_uri/index.html \$uri \$uri/ ${WPSUBDIR}/index.php?q=\$uri&\$args;

  # for wp cache enabler plugin
  #try_files \$cache_enabler_uri_webp \$cache_enabler_uri \$uri \$uri/ \$custom_subdir/index.php?\$args;   
  #open_file_cache off;

  # Wordpress Permalinks
  #try_files \$uri \$uri/ ${WPSUBDIR}/index.php?q=\$uri&\$args; 

  # Nginx level redis Wordpress
  # https://community.centminmod.com/posts/18828/
  #try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;

  }

location ~* ${WPSUBDIR}/(wp-login\.php) {
    limit_req zone=xwplogin burst=1 nodelay;
    #limit_conn xwpconlimit 30;
    auth_basic "Private";
    auth_basic_user_file /home/nginx/domains/$vhostname/htpasswd_wplogin;  
    include /usr/local/nginx/conf/php-wpsc.conf;
    ${MULTIPHP_INCLUDES}
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/(xmlrpc\.php) {
    limit_req zone=xwprpc burst=45 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    # https://jetpack.com/support/how-to-add-jetpack-ips-allowlist/
    include /usr/local/nginx/conf/jetpack_whitelist_ip.conf;
    ${MULTIPHP_INCLUDES}
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/wp-admin/(load-scripts\.php) {
    limit_req zone=xwprpc burst=5 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    ${MULTIPHP_INCLUDES}
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

location ~* ${WPSUBDIR}/wp-admin/(load-styles\.php) {
    limit_req zone=xwprpc burst=5 nodelay;
    #limit_conn xwpconlimit 30;
    include /usr/local/nginx/conf/php-wpsc.conf;
    ${MULTIPHP_INCLUDES}
    # https://community.centminmod.com/posts/18828/
    #include /usr/local/nginx/conf/php-rediscache.conf;
}

  $NONSUBDIR_INCLUDE
  include /usr/local/nginx/conf/php-wpsc.conf;
  ${MULTIPHP_INCLUDES}
  # https://community.centminmod.com/posts/18828/
  #include /usr/local/nginx/conf/php-rediscache.conf;
  ${PRESTATIC_INCLUDES}
  include /usr/local/nginx/conf/staticfiles.conf;
  include /usr/local/nginx/conf/drop.conf;
  #include /usr/local/nginx/conf/errorpage.conf;
  include /usr/local/nginx/conf/vts_server.conf;
}
END

fi

touch "/usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf"

cat > "/usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf" <<EEF
# prevent .zip, .gz, .tar, .bzip2 files from being accessed by default
# impossible for centmin mod to know which wp backup plugins they installed
# which may save backups to directories in wp-content/
# such plugins may deploy .htaccess protection but that isn't supported in
# nginx, so blocking access to these extensions is a workaround to cover all bases

# prepare for letsencrypt 
# https://community.centminmod.com/posts/17774/
location ~ /.well-known {
  location ~ /.well-known/acme-challenge/(.*) {
    more_set_headers    "Content-Type: text/plain";
    }
}

# WordPress OAuth discovery start
location = ${WPSUBDIR}/.well-known/oauth-protected-resource {
  include /usr/local/nginx/conf/503include-only.conf;
  try_files \$uri ${WPSUBDIR}/index.php?\$args;
}

location = ${WPSUBDIR}/.well-known/oauth-authorization-server {
  include /usr/local/nginx/conf/503include-only.conf;
  try_files \$uri ${WPSUBDIR}/index.php?\$args;
}
# WordPress OAuth discovery end

location ~* ${WPSUBDIR}/wp-content/cache/autoptimize/.*\.(js|css)\$ {
  include /usr/local/nginx/conf/php.conf;
  add_header AO-Fallback 1;
  try_files \$uri \$uri/ ${WPSUBDIR}/wp-content/autoptimize_404_handler.php;
  expires 30d;
}

# allow AJAX requests in themes and plugins
location ~ ^${WPSUBDIR}/wp-admin/admin-ajax.php$ { allow all; include /usr/local/nginx/conf/php.conf; }

location ~* ^${WPSUBDIR}/(wp-content)/(.*?)\.(zip|gz|tar|bzip2|7z)\$ { deny all; }

location ~ ^${WPSUBDIR}/wp-content/uploads/sucuri { deny all; }

location ~ ^${WPSUBDIR}/wp-content/updraft { deny all; }

# Block nginx-help log from public viewing
location ~* ${WPSUBDIR}/wp-content/uploads/nginx-helper/ { deny all; }

# WebP extension support if you are converting /uploads images to webp
location ~ ^${WPSUBDIR}/wp-content/uploads/ {
  #pagespeed off;
  #pagespeed unplugged;
  #autoindex on;
  #add_header X-Robots-Tag "noindex, nofollow";
  location ~* ^${WPSUBDIR}/wp-content/uploads/(.+/)?(.+)\.(png|jpe?g)\$ {
    expires 30d;
    #add_header Vary "Accept";
    add_header Cache-Control "public";
    try_files \$uri\$webp_extension \$uri =404;
  }
}

# Whitelist Exception for seo-by-rank-math
location ~ ^${WPSUBDIR}/wp-content/plugins/seo-by-rank-math/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for amp
location ~ ^${WPSUBDIR}/wp-content/plugins/amp/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for async-javascript
location ~ ^${WPSUBDIR}/wp-content/plugins/async-javascript/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for autoptimize
location ~ ^${WPSUBDIR}/wp-content/plugins/autoptimize/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for autoptimize-gzip
location ~ ^${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Security for wp-cloudflare-page-cache debug.log which is exposed to public access
# /wp-content/wp-cloudflare-super-page-cache/yourdomain.com/debug.log
location ~ ^${WPSUBDIR}/wp-content/wp-cloudflare-super-page-cache/${vhostname}/(debug.log)\$ {
  deny all;
}

# Whitelist Exception for wp-cloudflare-page-cache
location ~ ^${WPSUBDIR}/wp-content/plugins/wp-cloudflare-page-cache/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for cloudflare
location ~ ^${WPSUBDIR}/wp-content/plugins/cloudflare/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for post-grid
location ~ ^${WPSUBDIR}/wp-content/plugins/post-grid/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for breadcrumb-navxt
location ~ ^${WPSUBDIR}/wp-content/plugins/breadcrumb-navxt/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

location ~ ^${WPSUBDIR}/(wp-includes/js/tinymce/wp-tinymce.php) {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/onesignal-free-web-push-notifications//
location ~ ^${WPSUBDIR}/wp-content/plugins/onesignal-free-web-push-notifications/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/sparkpost/
location ~ ^${WPSUBDIR}/wp-content/plugins/sparkpost/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/sendgrid-email-delivery-simplified/
location ~ ^${WPSUBDIR}/wp-content/plugins/sendgrid-email-delivery-simplified/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/mailgun/
location ~ ^${WPSUBDIR}/wp-content/plugins/mailgun/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/mailjet-for-wordpress/
location ~ ^${WPSUBDIR}/wp-content/plugins/mailjet-for-wordpress/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/easy-wp-smtp/
location ~ ^${WPSUBDIR}/wp-content/plugins/easy-wp-smtp/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/postman-smtp/
location ~ ^${WPSUBDIR}/wp-content/plugins/postman-smtp/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/sendpress/
location ~ ^${WPSUBDIR}/wp-content/plugins/sendpress/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/wp-mail-bank/
location ~ ^${WPSUBDIR}/wp-content/plugins/wp-mail-bank/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/theme-check/
location ~ ^${WPSUBDIR}/wp-content/plugins/theme-check/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/woocommerce/
location ~ ^${WPSUBDIR}/wp-content/plugins/woocommerce/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/woocommerce-csvimport/
location ~ ^${WPSUBDIR}/wp-content/plugins/woocommerce-csvimport/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/advanced-custom-fields/
location ~ ^${WPSUBDIR}/wp-content/plugins/advanced-custom-fields/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/contact-form-7/
location ~ ^${WPSUBDIR}/wp-content/plugins/contact-form-7/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/duplicator/
location ~ ^${WPSUBDIR}/wp-content/plugins/duplicator/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/jetpack/
location ~ ^${WPSUBDIR}/wp-content/plugins/jetpack/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/nextgen-gallery/
location ~ ^${WPSUBDIR}/wp-content/plugins/nextgen-gallery/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/tinymce-advanced/
location ~ ^${WPSUBDIR}/wp-content/plugins/tinymce-advanced/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/updraftplus/
location ~ ^${WPSUBDIR}/wp-content/plugins/updraftplus/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/wordpress-importer/
location ~ ^${WPSUBDIR}/wp-content/plugins/wordpress-importer/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/wordpress-seo/
location ~ ^${WPSUBDIR}/wp-content/plugins/wordpress-seo/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/wpclef/
location ~ ^${WPSUBDIR}/wp-content/plugins/wpclef/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/mailchimp-for-wp/
location ~ ^${WPSUBDIR}/wp-content/plugins/mailchimp-for-wp/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/wp-optimize/
location ~ ^${WPSUBDIR}/wp-content/plugins/wp-optimize/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/si-contact-form/
location ~ ^${WPSUBDIR}/wp-content/plugins/si-contact-form/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/akismet/
location ~ ^${WPSUBDIR}/wp-content/plugins/akismet/ {
  location ~ ^${WPSUBDIR}/wp-content/plugins/akismet/(.+/)?(form|akismet)\.(css|js)\$ { allow all; expires 30d;}
  location ~ ^${WPSUBDIR}/wp-content/plugins/akismet/(.+/)?(.+)\.(png|gif)\$ { allow all; expires 30d;}
  location ~* ${WPSUBDIR}/wp-content/plugins/akismet/akismet/.*\.php\$ {
    include /usr/local/nginx/conf/php.conf;
    include /usr/local/nginx/conf/staticfiles.conf;
    # below include file needs to be manually created at that path and to be uncommented
    # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
    # allows you to add commonly shared settings to all wp plugin location matches which
    # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
    #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
    allow 127.0.0.1;
    deny all;
  }
}

# Whitelist Exception for https://wordpress.org/plugins/bbpress/
location ~ ^${WPSUBDIR}/wp-content/plugins/bbpress/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/buddypress/
location ~ ^${WPSUBDIR}/wp-content/plugins/buddypress/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/all-in-one-seo-pack/
location ~ ^${WPSUBDIR}/wp-content/plugins/all-in-one-seo-pack/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/google-analytics-for-wordpress/
location ~ ^${WPSUBDIR}/wp-content/plugins/google-analytics-for-wordpress/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/regenerate-thumbnails/
location ~ ^${WPSUBDIR}/wp-content/plugins/regenerate-thumbnails/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/wp-pagenavi/
location ~ ^${WPSUBDIR}/wp-content/plugins/wp-pagenavi/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/wordfence/
location ~ ^${WPSUBDIR}/wp-content/plugins/wordfence/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/really-simple-captcha/
location ~ ^${WPSUBDIR}/wp-content/plugins/really-simple-captcha/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/wp-pagenavi/
location ~ ^${WPSUBDIR}/wp-content/plugins/wp-pagenavi/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/ml-slider/
location ~ ^${WPSUBDIR}/wp-content/plugins/ml-slider/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/black-studio-tinymce-widget/
location ~ ^${WPSUBDIR}/wp-content/plugins/black-studio-tinymce-widget/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/disable-comments/
location ~ ^${WPSUBDIR}/wp-content/plugins/disable-comments/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for https://wordpress.org/plugins/better-wp-security/
location ~ ^${WPSUBDIR}/wp-content/plugins/better-wp-security/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for http://wlmsocial.com/
location ~ ^${WPSUBDIR}/wp-content/plugins/wlm-social/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for mediagrid timthumb
location ~ ^${WPSUBDIR}/wp-content/plugins/media-grid/classes/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for webp-express
location ~ ^${WPSUBDIR}/wp-content/plugins/webp-express/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Whitelist Exception for wp-shortcode  
location ~ ^${WPSUBDIR}/wp-content/plugins/wp-shortcode/ {
  include /usr/local/nginx/conf/php.conf;
  include /usr/local/nginx/conf/staticfiles.conf;
  # below include file needs to be manually created at that path and to be uncommented
  # by removing the hash # in front of below line to take effect. This wpwhitelist_common.conf
  # allows you to add commonly shared settings to all wp plugin location matches which
  # whitelist php processing access at /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpwhitelist_common.conf;
}

# Block PHP files in content directory.
location ~* ${WPSUBDIR}/wp-content/.*\.php\$ {
  deny all;
}

# Block PHP files in includes directory.
location ~* ${WPSUBDIR}/wp-includes/.*\.php\$ {
  deny all;
}

# Block PHP files in uploads, content, and includes directory.
location ~* ${WPSUBDIR}/(?:uploads|files|wp-content|wp-includes)/.*\.php\$ {
  deny all;
}

# Make sure files with the following extensions do not get loaded by nginx because nginx would display the source code, and these files can contain PASSWORDS!
location ~* \.(engine|inc|info|install|make|module|profile|test|po|sh|.*sql|theme|tpl(\.php)?|xtmpl)\$|^(\..*|Entries.*|Repository|Root|Tag|Template)\$|\.php_
{
return 444;
}

location ~* \.(tpl)\$
{
  deny all; 
}

#nocgi
location ~* \.(pl|cgi|py|sh|lua)\$ {
return 444;
}

#disallow
location ~* (w00tw00t) {
return 444;
}

location ~* ${WPSUBDIR}/(\.|wp-config\.php|wp-config\.txt|changelog\.txt|readme\.txt|readme\.html|license\.txt) { deny all; }

location ${WPSUBDIR}/wp-content/uploads/wp-personal-data-exports/ {
  location ~ ^${WPSUBDIR}/wp-content/uploads/wp-personal-data-exports/(.+/)?(.+)\.(zip)\$ { allow all; expires 30d; }
}

location ~* ${WPSUBDIR}/(wp-content)/(.*?)\.(zip|gz|tar|bzip2|7z|txt)\$ { deny all; }
EEF

# WP super cache
cat > "/usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf" <<EFF
set \$cache_uri \$request_uri;

if (\$request_method = POST) { set \$cache_uri 'null cache'; }

if (\$query_string != "") { set \$cache_uri 'null cache'; }

if (\$request_uri ~* "/(\?add-to-cart=|\?wc-ajax=|\?wc-api=|cart/|my-account/|checkout/|shop/checkout/|store/checkout/|wp-json/|customer-dashboard/|addons/|wp-admin/.*|xmlrpc\.php|wp-.*\.php|index\.php|feed/|sitemap(_index)?\.xml|[a-z0-9_-]+-sitemap([0-9]+)?\.xml)") { set \$cache_uri 'null cache'; }

# bypass cache for woocommerce
if ( \$arg_add-to-cart != "" ) { set \$cache_uri 'null cache'; }
if ( \$arg_wc-api != "" ) { set \$cache_uri 'null cache'; }

## bypass cache for empty woocommerce carts
#if ( \$cookie_woocommerce_items_in_cart != "0" ) { set \$cache_uri 'null cache'; }

if (\$http_cookie ~* "comment_author|wordpress_[a-f0-9]+|wp-postpass|wordpress_logged_in|wc-api|edd_items_in_cart|woocommerce_items_in_cart|woocommerce_cart_hash|woocommerce_recently_viewed|wc_session_cookie_HASH|wp_woocommerce_session_|wptouch_switch_toggle") { set \$cache_uri 'null cache'; }
EFF

# for nginx level redis cache
cat > "/usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf" <<XFF
# Block nginx-help log from public viewing
location ~* ${WPSUBDIR}/wp-content/uploads/nginx-helper/ { deny all; }

set \$skip_cache 0;

# exclude mobile devices from redis caching
if (\$redis_device = mobile) { set \$skip_cache 1; }

# POST requests and urls with a query string should always go to PHP
if (\$request_method = POST) {
  set \$skip_cache 1;
}

if (\$query_string != "") {
  set \$skip_cache 1;
}

# Bypass stored and new OAuth discovery responses at any WordPress path.
if (\$request_uri ~ "^/(?:[^/?]+/)*[.]well-known/oauth-(?:protected-resource|authorization-server)(?:[?]|\$)") {
  set \$skip_cache 1;
}

# Don't cache uris containing the following segments
if (\$request_uri ~* "\?add-to-cart=|\?wc-ajax=|\?wc-api=|/cart/|/my-account/|/checkout/|/shop/checkout/|/wp-json/|/store/checkout/|/customer-dashboard/|/addons/|/wp-admin/|/xmlrpc.php|wp-.*.php|/feed/|index.php|sitemap(_index)?.xml") {
  set \$skip_cache 1;
}

# Don't use the cache for logged in users or recent commenters
if (\$http_cookie ~* "comment_author|wordpress_[a-f0-9]+|wp-postpass|wordpress_no_cache|wordpress_logged_in|wc-api|edd_items_in_cart|woocommerce_items_in_cart|woocommerce_cart_hash|woocommerce_recently_viewed|wc_session_cookie_HASH|wp_woocommerce_session_|wptouch_switch_toggle") {
  set \$skip_cache 1;
}

# bypass cache for woocommerce
if (\$arg_add-to-cart != "") { set \$skip_cache 1; }
if (\$arg_wc-api != "") { set \$skip_cache 1; }

## bypass cache for empty woocommerce carts
#if (\$cookie_woocommerce_items_in_cart != "0") { 
#  set \$skip_cache 1;
#}

location /redis-fetch {
  internal  ;
  set  \$redis_key \$args;
  redis_pass  redisbackend;
  redis_connect_timeout 60000;
  redis_read_timeout 60000;
  redis_send_timeout 60000;
}

location /redis-store {
  internal  ;
  set_unescape_uri \$key \$arg_key ;
  redis2_query set \$key \$echo_request_body;
  redis2_query expire \$key 21600;
  redis2_pass  redisbackend;
  redis2_connect_timeout 60s;
  redis2_read_timeout 60s;
  redis2_send_timeout 60s;
}

location /redis-store-shortttl {
  internal  ;
  set_unescape_uri \$key \$arg_key ;
  redis2_query set \$key \$echo_request_body;
  redis2_query expire \$key 3600;
  redis2_pass  redisbackend;
  redis2_connect_timeout 60s;
  redis2_read_timeout 60s;
  redis2_send_timeout 60s;
}
XFF

cat > "/usr/local/nginx/conf/redisupstream.conf" <<GGG
map \$http_user_agent \$redis_device {
    default                                     'desktop';
    ~*(iPad|iPhone|Android|IEMobile|Blackberry) 'mobile';
    "~*Firefox.*Mobile"                         'mobile';
    "~*ipod.*mobile"                            'mobile';
    "~*Opera\ Mini"                             'mobile';
    "~*Opera\ Mobile"                           'mobile';
    "~*Mobile"                                  'mobile';
    "~*Tablet"                                  'mobile';
    "~*Kindle"                                  'mobile';
    "~*Windows\ Phone"                          'mobile';
}

upstream redisbackend {
  zone upstream_redis 64k;
  server 127.0.0.1:6379 weight=1 max_fails=3 fail_timeout=30s;
  #server 127.0.0.1:6380 weight=1 max_fails=3 fail_timeout=30s;
  #server 127.0.0.1:6381 weight=1 max_fails=3 fail_timeout=30s;
  #server 127.0.0.1:6382 weight=1 max_fails=3 fail_timeout=30s;
  #server 127.0.0.1:6383 weight=1 max_fails=3 fail_timeout=30s;
  #server 127.0.0.1:6384 weight=1 max_fails=3 fail_timeout=30s;

  #server 127.0.0.1:6380 backup;
  keepalive 4096;
}
GGG

REDISUPSTREAM_INCLUDECHECK=$(grep '/usr/local/nginx/conf/redisupstream.conf' /usr/local/nginx/conf/nginx.conf)
  if [[ -z "$REDISUPSTREAM_INCLUDECHECK" ]]; then
    echo
    echo "include file /usr/local/nginx/conf/redisupstream.conf add to nginx.conf"
      sed -i 's|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;\ninclude \/usr\/local\/nginx\/conf\/redisupstream.conf;|g' /usr/local/nginx/conf/nginx.conf
  fi

########### WP Super Cache Start ##############################
# only proceed in creating vhost if VHOSTNAME directory exist
INSTALL_APP=failed
if [[ -d "/home/nginx/domains/${vhostname}/public" ]]; then

  cecho "------------------------------------------------------------" $boldgreen
  if [[ "$wpscache" = [nN] ]]; then
    cacheenabler=y
    cecho "Setup Wordpress + Cache Enabler for $vhostname" $boldyellow
  elif [[ "$wpscache" = [yY] ]]; then
    cecho "Setup Wordpress + Super Cache for $vhostname" $boldyellow
  elif [[ "$wpscache" = 'redis' ]]; then
    cecho "Setup Wordpress + Redis Nginx Level Cache for $vhostname" $boldyellow
    installredisserver
  elif [[ "$wpscache" = 'fastcgicache' ]]; then
    cecho "Setup Wordpress + Fastcgi_cache PHP-FPM for $vhostname" $boldyellow
  fi
  cecho "------------------------------------------------------------" $boldgreen

  if [[ "$wpscache" = [nN] || "$wpscache" = 'redis' || "$wpscache" = 'fastcgicache' ]]; then
    echo
    echo "Using full static page caching may cause problems for mobile & tablet device"
    echo "visitors depending on your WP themes used so you may want to exclude those"
    echo
    wp_ask exclude_mobilecache "Do you want to exclude mobile/tablet devices from full page caching ? [y/n]: " "${CMWP_EXCLUDE_MOBILE:-y}"
    if [[ "$exclude_mobilecache" = [nN] ]]; then
      if [ -f "/usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf" ]; then
        sed -i "s|^if (\$wpfcgi_cache_mobile = 1) { set \$no_wpfastcgicache 1; }|#if (\$wpfcgi_cache_mobile = 1) { set \$no_wpfastcgicache 1; }|" "/usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf"
      fi
      if [ -f "/usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf" ]; then
        sed -i "s|^    if (\$cmwpcache_device = mobile) { set \$cache_uri 'nullcache'; }|#    if (\$cmwpcache_device = mobile) { set \$cache_uri 'nullcache'; }|" "/usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf"
      fi
      if [ -f "/usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf" ]; then
        sed -i "s|^if (\$redis_device = mobile) { set \$skip_cache 1; }|#if (\$redis_device = mobile) { set \$skip_cache 1; }|" "/usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf"
      fi
    fi
  fi

INSTALL_APP=ok
cd /home/nginx/domains/${vhostname}/public${WPSUBDIR} && \wp core download --allow-root || INSTALL_APP=failed
 
\wp core config --dbname=$DB --dbuser=$DBUSER --dbpass=$DBPASS --allow-root || INSTALL_APP=failed
 
NEWPREFIX=$(echo $RANDOM)
sed -i "s/'wp_';/'${NEWPREFIX}_';/g" wp-config.php

sed -i "/define( 'DB_COLLATE', '' );/ a\
/** Enable core updates for minor releases (default) **/\ndefine('DISABLE_WP_CRON', false);\ndefine('WP_AUTO_UPDATE_CORE', 'minor' );\ndefine('WP_POST_REVISIONS', 10 );\ndefine('EMPTY_TRASH_DAYS', 10 );\ndefine('WP_CRON_LOCK_TIMEOUT', 60 );\ndefine('CONCATENATE_SCRIPTS', false);\
" wp-config.php
if [[ "$wpscache" = 'fastcgicache' ]]; then
  sed -i "/define('CONCATENATE_SCRIPTS', false);/ a\
define( 'RT_WP_NGINX_HELPER_CACHE_PATH','/home/fastcgicache_wp/${fastcgicache_name}');\
" wp-config.php
fi

if [[ -z "$(crontab -l 2>&1 | grep '/${vhostname}/wp-cron.php')" ]]; then
    # generate random number of seconds to delay cron start
    # making sure they do not run at very same time during cron scheduling
    DELAY=$(echo ${RANDOM:0:3})
    crontab -l > cronjoblist
    mkdir -p /home/nginx/domains/${vhostname}/cronjobs
    cp cronjoblist /home/nginx/domains/${vhostname}/cronjobs/cronjoblist-before-wp-cron.txt
    # only insert cronjob if one doesn't already exist
    if [[ -z $(grep -F "/${vhostname}/wp-cron.php" cronjoblist) ]]; then
      if [[ "$wpcli_ssldefault" = '1' ]] || [[ "$vhostssl" = [yY] ]] || [[ "$vhostssl" = 'le' ]] || [[ "$vhostssl" = 'led' ]] || [[ "$vhostssl" = 'lelive' ]] || [[ "$vhostssl" = 'lelived' ]]; then
        echo "#*/15 * * * * sleep ${DELAY}s > /dev/null 2>&1; curl -skD - -H \"Cookie: wordpress_logged_in\" \"https://${vhostname}/wp-cron.php?doing_wp_cron\" -o /dev/null 2>&1" >> cronjoblist
      else
        echo "#*/15 * * * * sleep ${DELAY}s > /dev/null 2>&1; curl -skD - -H \"Cookie: wordpress_logged_in\" \"http://${vhostname}/wp-cron.php?doing_wp_cron\" -o /dev/null 2>&1" >> cronjoblist
      fi
    fi
    cp cronjoblist /home/nginx/domains/${vhostname}/cronjobs/cronjoblist-after-wp-cron.txt
    crontab cronjoblist
    rm -rf cronjoblist
    crontab -l
fi

\wp core install --url=http://${vhostname}${WPSUBDIR} --title="${vhostname}" --admin_email="${WPADMINEMAIL}" --admin_password="${WPADMINPASS}" --admin_name="${WPADMINUSER}" --allow-root || INSTALL_APP=failed
# there is no WordPress. Later steps set INSTALL_APP=failed too, for a WordPress that does not run
wp_absent=n
[[ "$INSTALL_APP" = ok ]] || wp_absent=y

# change admin userid from 1 to a random 6 digit number
# WP_PREFIX=$(wp eval 'echo $GLOBALS["table_prefix"];')
WUID=$(echo $RANDOM$RANDOM |cut -c1-6)
# \wp db query "UPDATE ${WP_PREFIX}wp_users SET ID=${WUID} WHERE ID=1; UPDATE ${WP_PREFIX}wp_usermeta SET user_id=${WUID} WHERE user_id=1" --allow-root
\wp db query "UPDATE ${NEWPREFIX}_users SET ID=${WUID} WHERE ID=1; UPDATE ${NEWPREFIX}_usermeta SET user_id=${WUID} WHERE user_id=1" --allow-root

if [[ "$setdisplayname" = [yY] ]]; then
  \wp user update ${WUID} --display_name="${WPADMIN_DISPLAYNAME}" --allow-root
fi

# add index on autoload
\wp db query "ALTER TABLE ${NEWPREFIX}_options ADD INDEX autoload_idx (autoload)" --allow-root

# change permalinks out of the box
\wp rewrite structure '/%post_id%/%postname%/' --allow-root

if [[ "$WPCLI_SUPERCACHEPLUGIN" = [yY] && ! -f /root/.wp-cli/commands/super-cache/cli.php ]]; then
  # https://github.com/wp-cli/wp-super-cache-cli.git
  mkdir -p /root/.wp-cli/commands
  time git clone https://github.com/wp-cli/wp-super-cache-cli.git /root/.wp-cli/commands/super-cache
  echo "require:" > /root/.wp-cli/config.yml
  echo "  - commands/super-cache/cli.php" >> /root/.wp-cli/config.yml
elif [ -f /root/.wp-cli/commands/super-cache/cli.php ]; then
  cd /root/.wp-cli/commands/super-cache
  git stash
  git pull
  cd /home/nginx/domains/${vhostname}/public${WPSUBDIR}
fi

if [[ "$responsivetheme" = [yY] ]]; then
  cecho "------------------------------------------------------------" $boldgreen
  \wp theme install responsive --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
fi
 
chown nginx:nginx /home/nginx/domains/${vhostname}/public
chown -R nginx:nginx /home/nginx/domains/${vhostname}/public

cd /home/nginx/domains/${vhostname}/public${WPSUBDIR}

chmod 0770 wp-content
chmod 0400 readme.html
rm -rf readme.html

# installed + activated by default

# install google native lazy load plugin
if [[ "$wp_google_lazyload" = [yY] ]]; then
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install native-lazyload --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
fi

# install classic editor plugin instead of gutenberg
if [[ "$wpclassic_editor" = [yY] ]]; then
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install classic-editor --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
fi

# wp super cache
if [[ "$wpscache" = [yY] ]]; then
  cecho "------------------------------------------------------------" $boldgreen
  if ! \wp plugin install wp-super-cache --activate --allow-root; then
    INSTALL_PART=failed
    wp_missing+=', the page cache'
  fi
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install wp-super-cache-clear-cache-menu --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
fi

# wp cache enabler
wp_ce_failed='n'
if [[ "$wpscache" = [nN] ]]; then
  cecho "------------------------------------------------------------" $boldgreen
  if [[ "$wp_ce_legacy" = [yY] ]]; then
    # Cache Enabler 1.4.9 (2020), kept from updates by Block Specific Plugin Updates
    wp_ce_option=cache-enabler
    if ! \wp plugin install cache-enabler --version=1.4.9 --force --activate --allow-root; then
      wp_ce_failed='y'
      INSTALL_PART=failed
      wp_missing+=', the page cache'
    fi
    \wp plugin install block-specific-plugin-updates --activate --allow-root
    \wp option update bpu_update_blocked_plugins cache-enabler/cache-enabler.php --allow-root
    chown nginx:nginx wp-content/advanced-cache.php
    chown -R nginx:nginx wp-content/plugins/cache-enabler
    cecho "------------------------------------------------------------" $boldgreen
    echo "configure cache-enabler 1.4.9"
    # incl_parameters: a query made only of these parameters is cached, the same list as the
    # $q_ignorearg nginx map. 1.4.9 matches the regex against each parameter name
    \wp option update cache-enabler "{\"expires\":6,\"clear_on_upgrade\":1,\"new_post\":1,\"new_comment\":1,\"update_product_stock\":0,\"webp\":0,\"compress\":1,\"excl_ids\":\"\",\"excl_paths\":\"\",\"excl_cookies\":\"\",\"incl_parameters\":\"/^(?:${wp_ce_tracking})\$/\",\"minify_html\":0}" --format=json --allow-root
    if [[ "$wp_ce_failed" != [yY] ]]; then
      cecho "Cache Enabler 1.4.9 is unmaintained: it caches pages that set a cookie and lacks the CVE-2026-19253 fix" $boldyellow
      cecho "to update the site to the latest Cache Enabler later, run: centmin-cli.sh wpcache migrate ${vhostname}" $boldyellow
    fi
  else
    # latest Cache Enabler: menu 22 needs 1.8.17 or newer (CVE-2026-19253 fix)
    wp_ce_option=cache_enabler
    wp_ce_ver=''
    if \wp plugin install cache-enabler --activate --allow-root; then
      wp_ce_ver=$(\wp plugin get cache-enabler --field=version --allow-root)
    fi
    cecho "------------------------------------------------------------" $boldgreen
    echo "configure cache-enabler ${wp_ce_ver}"
    if wp_ce_version_ok "$wp_ce_ver" && wp_ce_settings_apply all && wp_ce_muplugin_write wp-content; then
      chown nginx:nginx wp-content/advanced-cache.php
      chown -R nginx:nginx wp-content/plugins/cache-enabler wp-content/mu-plugins
      if [ -d wp-content/settings ]; then
        chown -R nginx:nginx wp-content/settings
      fi
    else
      # without its settings Cache Enabler would cache what menu 22 excludes: run uncached instead
      wp_ce_failed='y'
      INSTALL_PART=failed
      wp_missing+=', the page cache'
      \wp plugin deactivate cache-enabler --allow-root
      cecho "Error: Cache Enabler ${wp_ce_ver:-install} setup failed, the site runs without the page cache" $boldyellow
      [[ "$wp_absent" = y ]] || cecho "fix the cause, then run: centmin-cli.sh wpcache migrate ${vhostname}" $boldyellow
    fi
  fi
  if [[ "$WPCLI_CE_QUERYSTRING_INCLUDED" = [yY] ]]; then
    echo "WPCLI_CE_QUERYSTRING_INCLUDED='y' is no longer used: a query made only of tracking parameters is always cached"
  fi
  if [[ "$wp_ce_failed" != [yY] ]]; then
    if [ -f /usr/bin/jq ]; then
      \wp option get "$wp_ce_option" --format=json --allow-root | jq
    else
      \wp option get "$wp_ce_option" --format=json --allow-root
    fi
    # add define('WP_CACHE', true); to wp-config.php
    if [ ! "$(grep -w 'WP_CACHE' wp-config.php)" ]; then
    sed -i "/define( 'DB_HOST', 'localhost' );/ a\
define('WP_CACHE', true);\
" wp-config.php
    fi
  fi
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install autoptimize --activate --allow-root
  # echo "configure autoptimize"
  # \wp option update autoptimize_cache_clean 0 --allow-root
  # \wp option update autoptimize_cdn_url "" --allow-root
  # \wp option update autoptimize_css on --allow-root
  # \wp option update autoptimize_css_aggregate on --allow-root
  # \wp option update autoptimize_css_datauris "" --allow-root
  # \wp option update autoptimize_css_defer "" --allow-root
  # \wp option update autoptimize_css_defer_inline "" --allow-root
  # \wp option update autoptimize_css_exclude "wp-content/cache/, wp-content/uploads/, admin-bar.min.css, dashicons.min.css" --allow-root
  # \wp option update autoptimize_css_include_inline  on --allow-root
  # \wp option update autoptimize_css_inline "" --allow-root
  # \wp option update autoptimize_css_justhead "" --allow-root
  # \wp option update autoptimize_html on --allow-root
  # \wp option update autoptimize_html_keepcomments on --allow-root
  # \wp option update autoptimize_imgopt_launched     on --allow-root
  # \wp option update autoptimize_js on --allow-root
  # \wp option update autoptimize_js_aggregate on --allow-root
  # \wp option update autoptimize_js_exclude  "seal.js, js/jquery/jquery.js" --allow-root
  # \wp option update autoptimize_js_forcehead "" --allow-root
  # \wp option update autoptimize_js_include_inline "" --allow-root
  # \wp option update autoptimize_js_justhead "" --allow-root
  # \wp option update autoptimize_js_trycatch "" --allow-root
  # \wp option update autoptimize_optimize_checkout "" --allow-root
  # \wp option update autoptimize_optimize_logged ""  --allow-root
  # # \wp option update autoptimize_optimize_logged on --allow-root
  # \wp option update autoptimize_show_adv 1 --allow-root
  \wp option list --search=autoptimize_* --allow-root
  if [[ "$WP_AUTOPTIMIZE_GZIP" = [yY] ]]; then
    # https://community.centminmod.com/threads/15314/
    # https://github.com/centminmod/autoptimize-gzip
    echo
    echo "configure autoptimize-gzip https://community.centminmod.com/threads/15314/"
    mkdir -p "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip"
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/autoptimize-gzip.php" https://github.com/centminmod/autoptimize-gzip/raw/master/autoptimize-gzip.php
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/index.html" https://github.com/centminmod/autoptimize-gzip/raw/master/index.html
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/readme.md" https://github.com/centminmod/autoptimize-gzip/blob/master/readme.md
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/LICENSE" https://github.com/centminmod/autoptimize-gzip/raw/master/LICENSE
    chown -R nginx:nginx "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip"
    \wp plugin activate autoptimize-gzip --allow-root
    \wp plugin status autoptimize-gzip --allow-root
  fi
  cecho "------------------------------------------------------------" $boldgreen
fi

# redis nginx cache
if [[ "$wpscache" = 'redis' ]]; then
  cecho "------------------------------------------------------------" $boldgreen
  if ! \wp plugin install nginx-helper --activate --allow-root; then
    # the cache works, but nothing empties it when a post changes
    INSTALL_PART=failed
    wp_missing+=', the purge of the page cache (Nginx Helper)'
  fi
  cecho "------------------------------------------------------------" $boldgreen
  touch "/home/nginx/domains/${vhostname}/public/wp-content/uploads/nginx-helper/nginx.log"
  chmod 0660 "/home/nginx/domains/${vhostname}/public/wp-content/uploads/nginx-helper/nginx.log"
  chown nginx:nginx "/home/nginx/domains/${vhostname}/public/wp-content/uploads/nginx-helper/nginx.log"
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install autoptimize --activate --allow-root
  \wp option list --search=autoptimize_* --allow-root
  if [[ "$WP_AUTOPTIMIZE_GZIP" = [yY] ]]; then
    # https://community.centminmod.com/threads/15314/
    # https://github.com/centminmod/autoptimize-gzip
    echo
    echo "configure autoptimize-gzip https://community.centminmod.com/threads/15314/"
    mkdir -p "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip"
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/autoptimize-gzip.php" https://github.com/centminmod/autoptimize-gzip/raw/master/autoptimize-gzip.php
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/index.html" https://github.com/centminmod/autoptimize-gzip/raw/master/index.html
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/readme.md" https://github.com/centminmod/autoptimize-gzip/blob/master/readme.md
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/LICENSE" https://github.com/centminmod/autoptimize-gzip/raw/master/LICENSE
    chown -R nginx:nginx "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip"
    \wp plugin activate autoptimize-gzip --allow-root
    \wp plugin status autoptimize-gzip --allow-root
  fi
fi

# fastcgi_cache: Nginx Helper purges the cache files when posts change
if [[ "$wpscache" = 'fastcgicache' ]]; then
  cecho "------------------------------------------------------------" $boldgreen
  if ! \wp plugin install nginx-helper --activate --allow-root ||
    ! \wp option update rt_wp_nginx_helper_options '{"enable_purge":1,"cache_method":"enable_fastcgi","enable_map":0,"enable_log":0,"enable_stamp":1,"purge_homepage_on_edit":1,"purge_homepage_on_del":1,"purge_archive_on_edit":1,"purge_archive_on_del":1,"purge_archive_on_new_comment":1,"purge_archive_on_deleted_comment":1,"purge_page_on_mod":1,"purge_page_on_new_comment":1,"purge_page_on_deleted_comment":1,"purge_method":"unlink_files","purge_url":"","redis_hostname":"127.0.0.1","redis_port":"6379","redis_prefix":"nginx-cache:"}' --format=json --allow-root; then
    # the cache works, but nothing empties it when a post changes
    INSTALL_PART=failed
    wp_missing+=', the purge of the page cache (Nginx Helper)'
  fi
  \wp option get rt_wp_nginx_helper_options --format=json --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install autoptimize --activate --allow-root
  \wp option list --search=autoptimize_* --allow-root
  if [[ "$WP_AUTOPTIMIZE_GZIP" = [yY] ]]; then
    # https://community.centminmod.com/threads/15314/
    # https://github.com/centminmod/autoptimize-gzip
    echo
    echo "configure autoptimize-gzip https://community.centminmod.com/threads/15314/"
    mkdir -p "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip"
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/autoptimize-gzip.php" https://github.com/centminmod/autoptimize-gzip/raw/master/autoptimize-gzip.php
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/index.html" https://github.com/centminmod/autoptimize-gzip/raw/master/index.html
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/readme.md" https://github.com/centminmod/autoptimize-gzip/blob/master/readme.md
    wget -4 -cnv -O "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip/LICENSE" https://github.com/centminmod/autoptimize-gzip/raw/master/LICENSE
    chown -R nginx:nginx "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/autoptimize-gzip"
    \wp plugin activate autoptimize-gzip --allow-root
    \wp plugin status autoptimize-gzip --allow-root
  fi
  cecho "------------------------------------------------------------" $boldgreen
fi

cecho "------------------------------------------------------------" $boldgreen
\wp plugin install sucuri-scanner --activate --allow-root
cecho "------------------------------------------------------------" $boldgreen
\wp plugin install disable-xml-rpc --activate --allow-root
cecho "------------------------------------------------------------" $boldgreen
\wp plugin install cdn-enabler --activate --allow-root
cecho "------------------------------------------------------------" $boldgreen

if [[ "$WPPLUGINS_ALL" = [yY] ]]; then
  \wp plugin install rocket-lazy-load --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install wp-security-scan --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install limit-login-attempts --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install wp-updates-notifier --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install no-longer-in-directory --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  # \wp plugin install google-sitemap-generator --activate --allow-root
  # cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install wp-optimize --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  # \wp plugin install wp-smushit --activate --allow-root
  # cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install tpc-memory-usage --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install gtmetrix-for-wordpress --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install p3-profiler --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install wordpress-seo --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install updraftplus --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install google-analytics-for-wordpress --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install heartbeat-control --activate --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  
  # installed but disabled by default
  # cecho "------------------------------------------------------------" $boldgreen
  # \wp plugin install nginx-helper --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install query-monitor --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install go-newrelic --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install db-cache-reloaded-fix --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install google-authenticator --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install addthis-smart-layers --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install search-regex --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install disable-emojis --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install wp-user-avatar --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  \wp plugin install lazy-load-for-videos --allow-root
  cecho "------------------------------------------------------------" $boldgreen
  #\wp plugin install disable-xml-rpc-pingback --allow-root
  #cecho "------------------------------------------------------------" $boldgreen
fi # WPPLUGINS_ALL=y

# remove hello plugin
\wp plugin uninstall hello --allow-root

# allows user to add custom wp-cli commands after initiall install to
# further customise their installation. you create a custom file at
# /etc/centminmod/customwp_domain.com.inc where domain.com is the 
# intended centmin.sh menu option 22 vhost site domain for your wp
# installation. Then in that file add your wp-cli commands to the file
# wrapped in a shell function named mywpcmds() { yourcode }. i.e. for
# wp language install https://community.centminmod.com/posts/26045/
# the below check will check for /etc/centminmod/customwp_domain.com.inc
# file and then source include it into this routine and run the shell
# function named mywpcmds which contains your custom wp-cli cmds that will
# trigger and run
if [ -f "${CONFIGSCANBASE}/customwp_${vhostname}.inc" ]; then
    # default is at /etc/centminmod/customwp_${vhostname}.inc
    source "${CONFIGSCANBASE}/customwp_${vhostname}.inc"
    mywpcmds
fi

# update all plugins to make sure they are latest available
\wp plugin update --all --allow-root
echo
\wp plugin status --allow-root
cecho "------------------------------------------------------------" $boldgreen

if [[ -f /root/.wp-cli/commands/super-cache/cli.php && "$cacheenabler" != [yY] ]]; then
  \wp super-cache enable --allow-root
fi

chown -R nginx:nginx /home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/plugins/

# sucuri-scanner change SUCURI_DATA_STORAGE path above web root
# /home/nginx/domains/${vhostname}/sucuri_data_storage
if [ -d "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/uploads/sucuri" ]; then
  sucuri_datapath=$(echo "/home/nginx/domains/${vhostname}/sucuri_data_storage" | sed -e 's|/|\\\/|g')
  rm -rf "/home/nginx/domains/${vhostname}/sucuri_data_storage"
  mkdir -p "/home/nginx/domains/${vhostname}/sucuri_data_storage"
  chown nginx:nginx "/home/nginx/domains/${vhostname}/sucuri_data_storage"
  sed -i "s|\"}|\",\"sucuriscan_datastore_path\":\"$sucuri_datapath\"}|" "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/uploads/sucuri/sucuri-settings.php"
  sed -i 's|/|\\/|g' "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/uploads/sucuri/sucuri-settings.php"
  ls -lah "/home/nginx/domains/${vhostname}/sucuri_data_storage"
  \cp -Rpf /home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/uploads/sucuri/* "/home/nginx/domains/${vhostname}/sucuri_data_storage"
  cat "/home/nginx/domains/${vhostname}/sucuri_data_storage/sucuri-settings.php"
fi

# write permissions for log
if [ -f wp-content/plugins/tpc-memory-usage/logs/tpcmem.log ]; then
  chmod 0660 wp-content/plugins/tpc-memory-usage/logs/tpcmem.log
fi

# fix tcpmem.css incorrect reference to images
if [ -f wp-content/plugins/tpc-memory-usage/css/tpcmem.css ]; then
  sed -i 's|(images\/|(..\/images\/|g' wp-content/plugins/tpc-memory-usage/css/tpcmem.css
fi

if [[ "$wpscache" = [nN] ]]; then
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.conf" ]; then
        sed -i "s|^  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf|  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|^  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|try_files /wp-content/cache/supercache/\$http_host|#try_files /wp-content/cache/supercache/\$http_host|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|#try_files \$cache_enabler_uri_webp \$cache_enabler_uri|try_files \$cache_enabler_uri_webp \$cache_enabler_uri|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        # nginx open_file_cache would serve a cleared cache file for up to open_file_cache_valid
        sed -i "s|^  #open_file_cache off;|  open_file_cache off;|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
    fi
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
        sed -i "s|^  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf|  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|^  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|try_files /wp-content/cache/supercache/\$http_host|#try_files /wp-content/cache/supercache/\$http_host|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|#try_files \$cache_enabler_uri_webp \$cache_enabler_uri|try_files \$cache_enabler_uri_webp \$cache_enabler_uri|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        # nginx open_file_cache would serve a cleared cache file for up to open_file_cache_valid
        sed -i "s|^  #open_file_cache off;|  open_file_cache off;|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
    fi
fi

if [[ "$wpscache" = 'redis' ]]; then
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.conf" ]; then
        sed -i "s|^  #include /usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf;|  include /usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf;|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|^  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|try_files /wp-content/cache/supercache/\$http_host|#try_files /wp-content/cache/supercache/\$http_host|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|#try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;|try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|include /usr/local/nginx/conf/php-wpsc.conf;|#include /usr/local/nginx/conf/php-wpsc.conf;|g" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|#include /usr/local/nginx/conf/php-rediscache.conf;|include /usr/local/nginx/conf/php-rediscache.conf;|g" /usr/local/nginx/conf/conf.d/${vhostname}.conf
    fi
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
        sed -i "s|^  #include /usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf;|  include /usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf;|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|^  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|try_files /wp-content/cache/supercache/\$http_host|#try_files /wp-content/cache/supercache/\$http_host|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|#try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;|try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|include /usr/local/nginx/conf/php-wpsc.conf;|#include /usr/local/nginx/conf/php-wpsc.conf;|g" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|#include /usr/local/nginx/conf/php-rediscache.conf;|include /usr/local/nginx/conf/php-rediscache.conf;|g" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
    fi
fi

# fastcgi_cache uses the same try_files line as redis, and its own php include
if [[ "$wpscache" = 'fastcgicache' ]]; then
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.conf" ]; then
        sed -i "s|^  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf;|  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf;|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|^  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|try_files /wp-content/cache/supercache/\$http_host|#try_files /wp-content/cache/supercache/\$http_host|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|#try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;|try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;|" /usr/local/nginx/conf/conf.d/${vhostname}.conf
        sed -i "s|include /usr/local/nginx/conf/php-wpsc.conf;|include /usr/local/nginx/conf/wpincludes/${vhostname}/php-fastcgicache.conf;|g" /usr/local/nginx/conf/conf.d/${vhostname}.conf
    fi
    if [ -f "/usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf" ]; then
        sed -i "s|^  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf;|  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf;|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|^  include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|  #include /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|try_files /wp-content/cache/supercache/\$http_host|#try_files /wp-content/cache/supercache/\$http_host|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|#try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;|try_files \$uri \$uri/ ${WPSUBDIR}/index.php?\$args;|" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
        sed -i "s|include /usr/local/nginx/conf/php-wpsc.conf;|include /usr/local/nginx/conf/wpincludes/${vhostname}/php-fastcgicache.conf;|g" /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
    fi
fi

if [[ "$wpscache" = [nN] ]]; then
  # cache enabler expiry cronjob setup
    DELAY=$(echo ${RANDOM:0:3})
    crontab -l > cronjoblist
    mkdir -p /home/nginx/domains/${vhostname}/cronjobs
    cp cronjoblist /home/nginx/domains/${vhostname}/cronjobs/cronjoblist-before-wp-cacheenabler.txt
    # only insert cronjob if one doesn't already exist
    if [[ -z $(grep -F "\"$vhostname cacheenabler cron\"" cronjoblist) ]]; then
      echo "16 23 * * * echo \"$vhostname cacheenabler cron\" > /dev/null 2>&1; sleep ${DELAY}s > /dev/null 2>&1; rm -rf /home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/cache/cache-enabler/* > /dev/null 2>&1" >> cronjoblist
    fi
    cp cronjoblist /home/nginx/domains/${vhostname}/cronjobs/cronjoblist-after-wp-cacheenabler.txt
    crontab cronjoblist
    rm -rf cronjoblist
    crontab -l
fi

if [[ "$wpscache" = [nN] ]]; then
  if [ -f wp-content/plugins/wp-super-cache/wp-cache-config-sample.php ]; then
    \cp -af wp-content/plugins/wp-super-cache/wp-cache-config-sample.php wp-content/wp-cache-config.php
  fi
  if [ -f wp-content/plugins/wp-super-cache/advanced-cache.php ]; then
    \cp -af wp-content/plugins/wp-super-cache/advanced-cache.php wp-content/advanced-cache.php
  fi
fi
mkdir -p wp-content/cache/
mkdir -p wp-content/cache/supercache/
chown -R nginx:nginx wp-content/
chmod -R 0770 wp-content/cache/
chmod 0750 wp-content
umask 022
fi
########### WP Super Cache End ##############################

  cecho "------------------------------------------------------------" $boldgreen
  cecho "Created uninstall script" $boldyellow
  cecho "/root/tools/wp_uninstall_${vhostname}.sh" $boldyellow
  cecho "------------------------------------------------------------" $boldgreen

# a fastcgi_cache site also drops its cache zone and cache files, so a new site
# with the same name does not serve this site's cached pages
wp_uninstall_fastcgicache=''
if [[ "$wpscache" = 'fastcgicache' ]]; then
  wp_uninstall_fastcgicache="sed -i '/ keys_zone=${fastcgicache_name}:/d' /usr/local/nginx/conf/wpfastcgi_cache_path_includes.conf
rm -rf /home/fastcgicache_wp/${fastcgicache_name}"
fi

# an FTP user that this run did not add can be another site's: leave it alone
wp_uninstall_ftp=''
if [[ "$INSTALL_FTP" = ok || "$INSTALL_FTP" = nodb ]]; then
  wp_uninstall_ftp="pure-pw userdel $ftpuser >/dev/null 2>&1 && pure-pw mkdb >/dev/null 2>&1"
fi

# for sed: the cron lines of shop.example.com are not those of example.com
wp_host_re=${vhostname//./[.]}
cat > "/root/tools/wp_uninstall_${vhostname}.sh" <<END
#!/bin/bash
echo "-------------------------------------------------------------------------"
echo "Do you want to uninstall/delete WP install for ${vhostname}"
echo "This will delete all data from /home/nginx/domains/${vhostname}"
echo "including any non-wordpress data installed at /home/nginx/domains/${vhostname}"
echo "This script will NOT delete the database, you will have to manually remove the"
echo "database named: $DB"
echo "Please backup your MySQL database called $DB before deleting"
echo "-------------------------------------------------------------------------"
read -ep "Uninstall WP Install For ${vhostname} [y/n]: " uninstall
echo
if [[ "\$uninstall" != [yY] ]]; then
  exit
fi

rm -rf /usr/local/nginx/conf/conf.d/${vhostname}.conf
rm -rf /usr/local/nginx/conf/conf.d/${vhostname}.ssl.conf
rm -rf /home/nginx/domains/${vhostname}
rm -rf /usr/local/nginx/conf/wpincludes/${vhostname}/wpsecure_${vhostname}.conf
rm -rf /usr/local/nginx/conf/wpincludes/${vhostname}/wpsupercache_${vhostname}.conf
rm -rf /root/tools/wp_updater_${vhostname}.sh
rm -rf /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.crt
rm -rf /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.key
rm -rf /usr/local/nginx/conf/ssl/${vhostname}/${vhostname}.csr
rm -rf /usr/local/nginx/conf/ssl/${vhostname}
rm -rf /usr/local/nginx/conf/wpincludes/${vhostname}/rediscache_${vhostname}.conf
rm -rf /usr/local/nginx/conf/wpincludes/${vhostname}/wpcacheenabler_${vhostname}.conf
rm -rf /usr/local/nginx/conf/wpincludes/${vhostname}/wpfastcgicache_include_${vhostname}.conf
rm -rf /usr/local/nginx/conf/wpincludes/${vhostname}/php-fastcgicache.conf
rm -rf /usr/local/nginx/conf/wpincludes/${vhostname}/wpinfo.sh
rm -rf /root/.acme.sh/${vhostname}
rm -rf /root/.acme.sh/${vhostname}_ecc
rm -rf /usr/local/nginx/conf/acmevhostbackup/${vhostname}.ssl.conf-acmebackup-*
rm -rf /usr/local/nginx/conf/acmevhostbackup/${vhostname}.conf-backup-removal-https-default-*
${wp_uninstall_fastcgicache}
# not in a file: the current folder can be one that was deleted above. Only a complete list is loaded, as
# the cron jobs of everything else on this server are in it too
cron_failed=n
if cronjobs=\$(crontab -l); then
  cronjobs=\$(printf '%s\n' "\$cronjobs" | sed -r -e '/wp_updater_${wp_host_re}[.]sh([^[:alnum:].-]|\$)/d' -e '/\/${wp_host_re}\/wp-cron[.]php/d' -e '/"${wp_host_re} cacheenabler cron"/d') &&
    printf '%s\n' "\$cronjobs" | crontab - || cron_failed=y
elif ! crontab -l 2>&1 | grep -q '^no crontab for '; then
  cron_failed=y
fi
if [[ "\$cron_failed" = y ]]; then
  echo "FAILED: the cron jobs of ${vhostname} are still there. Delete their lines with: crontab -e"
fi
${wp_uninstall_ftp}
if [ -x /etc/init.d/nginx ]; then
  /etc/init.d/nginx restart
else
  systemctl restart nginx
fi && [[ "\$cron_failed" = n ]]
END

chmod 0700 /root/tools/wp_uninstall_${vhostname}.sh
wp_uninstall_vhostcheck /root/tools/wp_uninstall_${vhostname}.sh

  cecho "------------------------------------------------------------" $boldgreen
  cecho "Created wp_updater_${vhostname}.sh script" $boldyellow
  cecho "/root/tools/wp_updater_${vhostname}.sh" $boldyellow
  cecho "------------------------------------------------------------" $boldgreen


if [ -f "/usr/local/nginx/conf/wpincludes/$vhostname/emailfrom.ini" ]; then
  # SETWPADMINEMAIL_FROM=yourcustom-from-emailaddress
  . "/usr/local/nginx/conf/wpincludes/$vhostname/emailfrom.ini"
fi

if [[ "$SETWPADMINEMAIL_FROM" ]]; then
  WPADMINEMAIL_FROM="$SETWPADMINEMAIL_FROM"
else
  WPADMINEMAIL_FROM="$WPADMINEMAIL"
fi

cat > "/root/tools/wp_updater_${vhostname}.sh" <<ENDA
#!/bin/bash
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/root/bin:/root/bin:/bin
EMAIL=$WPADMINEMAIL
EMAILFROM=$WPADMINEMAIL_FROM
DT=\$(date +"%d%m%y-%H%M%S")
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8

{
cd /home/nginx/domains/${vhostname}/public${WPSUBDIR}
echo "/home/nginx/domains/${vhostname}/public${WPSUBDIR}"
# wait for a centmin-cli.sh wpcache migrate run on this site
exec 98>/run/centminmod-wpcache-${vhostname}.lock
flock -w 600 98 || { echo "skipping updates: centmin-cli.sh wpcache migrate ${vhostname} is still running"; exit 1; }
#/usr/bin/wp cli update --allow-root
echo "update wp-cli"
# a signed WP-CLI release replaces /usr/bin/wp only if it starts with the php
# in this script's PATH; refresh copies of this block with wpcli.sh fix-updater
/usr/local/src/centminmod/addons/wpcli.sh cli-update || echo "wp-cli update not applied (exit \$?): keeping the current /usr/bin/wp"
if ! /usr/bin/wp --info --allow-root; then
  echo "skipping plugin updates: /usr/bin/wp does not start with \$(command -v php)"
  exit 1
fi
/usr/bin/wp plugin status --allow-root
/usr/bin/wp plugin update --all --allow-root | tee .wpcli-status
wp_plugin_rc=\${PIPESTATUS[0]}
#/usr/bin/wp core check-update --allow-root

# WordPress turns off its own background updates when it finds version control
# files in its web root or in any directory above it, / included. .git is a file
# in a git worktree or submodule
wp_vcs_dir=\$(pwd -P)
while :; do
  wp_vcs_dir=\${wp_vcs_dir%/}
  for wp_vcs in .git .svn .hg .bzr; do
    if [ -e "\$wp_vcs_dir/\$wp_vcs" ]; then
      echo "WARNING: found \$wp_vcs_dir/\$wp_vcs - WordPress may skip its automatic core security updates on this site"
      echo "  move it away from the web root and the directories above it, or update WordPress core yourself: wp core update --minor --allow-root"
    fi
  done
  [[ -n "\$wp_vcs_dir" ]] || break
  wp_vcs_dir=\${wp_vcs_dir%/*}
done

# for major core updates uncomment 3 lines directly below
#/usr/bin/wp core update --allow-root
#/usr/bin/wp core update-db --allow-root
#/usr/bin/wp core update --allow-root

# for minor core updates uncomment 3 lines directly below
#/usr/bin/wp core update --minor --allow-root
#/usr/bin/wp core update-db --allow-root
#/usr/bin/wp core update --minor --allow-root

chown -R nginx:nginx /home/nginx/domains/${vhostname}/public${WPSUBDIR}
if [[ -f .wpcli-status && ! "\$(grep -w 'Plugin already updated' .wpcli-status)" ]]; then
  exec 99>/tmp/wp_updater_phpfpm.lock
  if flock -n -x 99; then
    # only do php-fpm reload when zend opcache caching is enabled and revalidation
    # frequency is greater than 10 seconds set by opcache.revalidate_freq php setting
    if [[ "\$(php --ri "Zend Opcache" >/dev/null 2>&1; echo \$?)" -eq '0' && "\$(php --ri "Zend Opcache" | awk '/opcache.revalidate_freq/ {print \$3}')" -gt '10' ]]; then
      if [ -x /etc/init.d/php-fpm ]; then
        /etc/init.d/php-fpm reload
      else
        systemctl reload php-fpm
      fi
    fi
  rm -rf /tmp/wp_updater_phpfpm.lock
  else
  echo "already detected running process"
  echo "skipping php-fpm reload"
  fi
fi
rm -rf .wpcli-status
exit "\${wp_plugin_rc:-0}"
} 2>&1 | tee /home/nginx/domains/${vhostname}/log/wp_updater-\${DT}.log
wp_updater_rc=\${PIPESTATUS[0]}
wp_updater_status=''
if [[ "\$wp_updater_rc" -ne 0 ]]; then
  wp_updater_status=" FAILED (exit \$wp_updater_rc)"
fi
if [ -f /usr/sbin/sendmail ]; then
sendmail -i \$EMAIL <<END
From: \$EMAILFROM
To: \$EMAIL
Subject: Wordpress WP-CLI Auto Update\${wp_updater_status} \$(date)

\$(cat /home/nginx/domains/${vhostname}/log/wp_updater-\${DT}.log)

END
else
  cat -v /home/nginx/domains/${vhostname}/log/wp_updater-\${DT}.log | /usr/bin/tr -cd '\11\12\15\40-\176' | sed -r "s/\x1B\[([0-9]{1,2}(;[0-9]{1,2})?)?[m|K]//g" | dos2unix | mail -r \$EMAILFROM -s "Wordpress WP-CLI Auto Update\${wp_updater_status} \$(date)" \$EMAIL
fi
#rm -rf /home/nginx/domains/${vhostname}/log/wp_updater-\${DT}.log
exit "\$wp_updater_rc"
ENDA

chmod 0700 /root/tools/wp_updater_${vhostname}.sh

if [[ -z "$(crontab -l 2>&1 | grep -F "/wp_updater_${vhostname}.sh ")" ]]; then
    # generate random number of seconds to delay cron start
    # making sure wp_updater for several wordpress nginx installs
    # do not run at very same time during cron scheduling
    crontab -l > cronjoblist

    DELAY=$(echo ${RANDOM:0:3})
    DELAY_DUPCHECK=$(echo $DELAY | cut -c1,2)
    echo $DELAY
    echo $DELAY_DUPCHECK

    # while [[ "$(crontab -l | awk '/ sleep / {print $7}' | grep "$DELAY_DUPCHECK")" ]]; do
    #   cat cronjoblist | awk '/ sleep / {print $7}' | while read s; do 
    #     CRONSLEEP_CHECK=$(echo $s | cut -c1,2)
    #     echo "CRONSLEEP_CHECK = $CRONSLEEP_CHECK"
    #     if [[ "$CRONSLEEP_CHECK" -eq "$DELAY_DUPCHECK" ]]; then
    #       DELAY=$(echo ${RANDOM:0:3})
    #       DELAY_DUPCHECK=$(echo $DELAY | cut -c1,2)
    #       echo $DELAY
    #       echo $DELAY_DUPCHECK
    #     fi
    #   done
    #   echo "final $DELAY"
    #   echo "final $DELAY_DUPCHECK"
    # done

    # ensure random sleep times do not overlap https://community.centminmod.com/posts/51310/
    while [[ "$(cat cronjoblist | awk '/ sleep / {print $7}' | grep -w "$DELAY_DUPCHECK")" ]] && [[ "$(cat cronjoblist | awk '/ sleep / {print $7}' | grep -w "$DELAY")" ]]; do
      DELAY=$(echo ${RANDOM:0:3})
      DELAY_DUPCHECK=$(echo $DELAY | cut -c1,2)
      echo $DELAY
      echo $DELAY_DUPCHECK
      echo "calculated $DELAY"
      echo "calculated $DELAY_DUPCHECK"
    done
    echo "final $DELAY"
    echo "final $DELAY_DUPCHECK"

    mkdir -p /home/nginx/domains/${vhostname}/cronjobs
    cp cronjoblist /home/nginx/domains/${vhostname}/cronjobs/cronjoblist-before-wp-updater.txt
    echo "0 */8 * * * sleep ${DELAY}s > /dev/null 2>&1;/root/tools/wp_updater_${vhostname}.sh >/dev/null 2>&1" >> cronjoblist
    cp cronjoblist /home/nginx/domains/${vhostname}/cronjobs/cronjoblist-after-wp-updater.txt
    crontab cronjoblist
    rm -rf cronjoblist
    crontab -l
fi

echo 
cecho "-------------------------------------------------------------" $boldyellow
if [ -f "${SCRIPT_DIR}/tools/autoprotect.sh" ]; then
  "${SCRIPT_DIR}/tools/autoprotect.sh"
fi

# a site on a PHP slot: point its vhost files at the slot once autoprotect has written its include.
# WordPress is installed by now, so a failed switch leaves the site on the primary PHP
wp_fpm_unit=php-fpm
if [[ -n "${WP_PHPSLOT_ID:-}" ]]; then
  # under the phpslot lock (waiting up to 2 minutes for another phpslot command), so a
  # phpslot remove of this slot cannot run meanwhile; the switch reloads nginx and checks it
  if php_slot_lock 120 && php_slot_vhost_switch "$vhostname" "$WP_PHPSLOT_ID"; then
    wp_fpm_unit="php${WP_PHPSLOT_ID}-fpm"
  else
    INSTALL_PART=failed
    wp_missing+=", PHP slot $WP_PHPSLOT_ID"
    cecho "WARNING: $vhostname stays on the primary PHP; to move it later: centmin-cli.sh phpslot switch $vhostname $WP_PHPSLOT_ID" $boldyellow
    # the PHP check before the install covered the slot, not the primary PHP
    wp_primary_phpid=$(/usr/local/bin/php -n -r 'echo PHP_VERSION_ID;' 2>/dev/null)
    if [[ ! "$wp_primary_phpid" =~ ^[0-9]+$ ]] || (( wp_primary_phpid < 70400 )); then
      cecho "WARNING: the primary PHP is not PHP 7.4 or newer, which WordPress 7 needs: move $vhostname to the slot before using it" $boldyellow
      [[ -z "$wp_primary_phpid" ]] || INSTALL_APP=failed
    fi
  fi
  php_slot_unlock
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

cmservice "$wp_fpm_unit" restart || INSTALL_APP=failed
# Cache Enabler: drop any page cached before PHP-FPM reloaded the new settings
if [[ "$wpscache" = [nN] && "$wp_ce_legacy" != [yY] && "$wp_ce_failed" != [yY] ]]; then
  rm -rf "/home/nginx/domains/${vhostname}/public${WPSUBDIR}/wp-content/cache/cache-enabler/"*
fi
if [[ "$PUREFTPD_DISABLED" = [nN] ]]; then
  cmservice pure-ftpd restart
fi

# left behind with passwords in it by an interrupted run of an older version
if [ -f /tmp/setupwp.log ]; then
  rm -rf /tmp/setupwp.log
fi

if [[ "$LETSENCRYPT_DETECT" = [yY] && "$INSTALL_SITE" = ok && "$INSTALL_APP" = ok ]]; then
  if [ -f "${SCRIPT_DIR}/addons/acmetool.sh" ] && [[ "$vhostssl" = 'le' ]]; then
    echo
    cecho "-------------------------------------------------------------" $boldyellow
    echo "ok: ${SCRIPT_DIR}/addons/acmetool.sh"
    chmod +x "${SCRIPT_DIR}/addons/acmetool.sh"
    echo ""${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" wptest"
    "${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" wptest && INSTALL_TLS=ok
    cecho "-------------------------------------------------------------" $boldyellow
    echo
  elif [ -f "${SCRIPT_DIR}/addons/acmetool.sh" ] && [[ "$vhostssl" = 'led' ]]; then
    echo
    cecho "-------------------------------------------------------------" $boldyellow
    echo "ok: ${SCRIPT_DIR}/addons/acmetool.sh"
    chmod +x "${SCRIPT_DIR}/addons/acmetool.sh"
    echo ""${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" wptestd"
    "${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" wptestd && INSTALL_TLS=ok
    cecho "-------------------------------------------------------------" $boldyellow
    echo
  elif [ -f "${SCRIPT_DIR}/addons/acmetool.sh" ] && [[ "$vhostssl" = 'lelive' ]]; then
    echo
    cecho "-------------------------------------------------------------" $boldyellow
    echo "ok: ${SCRIPT_DIR}/addons/acmetool.sh"
    chmod +x "${SCRIPT_DIR}/addons/acmetool.sh"
    echo ""${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" wplive"
    "${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" wplive && INSTALL_TLS=ok
    cecho "-------------------------------------------------------------" $boldyellow
    echo
  elif [ -f "${SCRIPT_DIR}/addons/acmetool.sh" ] && [[ "$vhostssl" = 'lelived' ]]; then
    echo
    cecho "-------------------------------------------------------------" $boldyellow
    echo "ok: ${SCRIPT_DIR}/addons/acmetool.sh"
    chmod +x "${SCRIPT_DIR}/addons/acmetool.sh"
    echo ""${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" wplived"
    "${SCRIPT_DIR}/addons/acmetool.sh" issue "$vhostname" wplived && INSTALL_TLS=ok
    cecho "-------------------------------------------------------------" $boldyellow
    echo
  fi
  # run lestdebug.net API check
  if [[ "$vhostssl" = 'le' || "$vhostssl" = 'led' || "$vhostssl" = 'lelive' || "$vhostssl" = 'lelived' ]]; then
    run_letsdebug "$vhostname"
  fi
fi

# WordPress gets its https:// address when HTTPS works as asked. After a failed SSL certificate
# order http:// still works for le and lelive, so WordPress stays on it. For led and lelived
# acmetool.sh already sends http:// to https:// and removed the http vhost: only https:// is left
wp_scheme=http
if [[ "$INSTALL_TLS" = ok ]] || [[ "$INSTALL_TLS" = failed && ! -f "/usr/local/nginx/conf/conf.d/${vhostname}.conf" ]]; then
  wp_scheme=https
  if ! \wp option update home "https://${vhostname}${WPSUBDIR}"  --allow-root ||
     ! \wp option update siteurl "https://${vhostname}${WPSUBDIR}"  --allow-root; then
    INSTALL_PART=failed
    wp_missing+=', the https:// address'
  fi
fi

# create /usr/local/nginx/conf/wpincludes/${vhostname}/wpinfo.sh
if [ -d "/usr/local/nginx/conf/wpincludes/${vhostname}" ]; then
cat > "/usr/local/nginx/conf/wpincludes/${vhostname}/wpinfo.sh" <<EOF
#!/bin/bash
WPSITE_INSTALLPATH='/home/nginx/domains/${vhostname}/public'
cd \$WPSITE_INSTALLPATH;
wp cli version --allow-root;
echo "WP-Home    \$(wp option get home --allow-root)";
echo "WP-SiteURL \$(wp option get siteurl --allow-root)";
wp core version --extra --allow-root | column -t;
wp user list --role=administrator --allow-root;
wp config list --allow-root;
wp plugin list --allow-root;
wp theme list --allow-root;
EOF
chmod +x /usr/local/nginx/conf/wpincludes/${vhostname}/wpinfo.sh
fi

# this part shows every password, so its log is private from its first line
# and never shared with another site: noclobber refuses a file that exists
wp_info_log="${CENTMINLOGDIR}/setupwp-$(date +"%d%m%y-%H%M%S")-${vhostname}.log"
until ( umask 077; set -C; : > "$wp_info_log" ) || [ ! -e "$wp_info_log" ]; do
  wp_info_log="${wp_info_log%.log}-2.log"
done
{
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
if [[ "$INSTALL_APP" != ok ]]; then
  cecho "Wordpress for $vhostname FAILED, see the messages above" $boldyellow
elif [[ -n "$wp_missing" ]]; then
  cecho "Wordpress for $vhostname works, but without: ${wp_missing#, }" $boldyellow
fi
nginx_auditd_sync
echo
if [[ "$wpcli_ssldefault" != '1' ]]; then
  cecho "domain: http://$vhostname" $boldyellow
  cecho "vhost conf file for $vhostname created: /usr/local/nginx/conf/conf.d/$vhostname.conf" $boldwhite
fi
if [[ "$vhostssl" = [yY] ]] || [[ "$vhostssl" = 'le' ]] || [[ "$vhostssl" = 'led' ]] || [[ "$vhostssl" = 'lelive' ]] || [[ "$vhostssl" = 'lelived' ]]; then
  echo
  if [[ "$INSTALL_TLS" = ok ]]; then
    cecho "vhost ssl for $vhostname created successfully" $boldwhite
  else
    site_install_tls_failed "$vhostssl" "${SCRIPT_DIR}/addons/acmetool.sh" wp
    if [[ "$INSTALL_SITE" = ok && "$INSTALL_APP" = ok && "$wp_scheme" = http ]]; then
      cecho "WordPress stays on http:// until then. After it works, switch WordPress to https:// with:" $boldyellow
      cecho "cd /home/nginx/domains/${vhostname}/public${WPSUBDIR}" $boldyellow
      cecho "wp option update home https://${vhostname}${WPSUBDIR} --allow-root" $boldyellow
      cecho "wp option update siteurl https://${vhostname}${WPSUBDIR} --allow-root" $boldyellow
    fi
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
cecho "------------------------------------------------------------" $boldgreen
cecho "SSH commands to uninstall created Wordpress install and Nginx vhost:" $boldyellow
cecho "  /root/tools/wp_uninstall_${vhostname}.sh" $boldyellow
cecho "------------------------------------------------------------" $boldgreen
echo
cecho "------------------------------------------------------------" $boldgreen
cecho "Wordpress Auto Updater created at:" $boldyellow
cecho "  /root/tools/wp_updater_${vhostname}.sh" $boldyellow
cecho "cronjob set for every 8 hours update (3x times per day)" $boldyellow
cecho "------------------------------------------------------------" $boldgreen
echo
cecho "Wordpress domain: $vhostname" $boldyellow
cecho "Wordpress DB Name: $DB" $boldyellow
cecho "Wordpress DB User: $DBUSER" $boldyellow
cecho "Wordpress DB Pass: $DBPASS" $boldyellow
cecho "Wordpress Admin User ID: ${WUID}" $boldyellow
cecho "Wordpress Admin User: $WPADMINUSER" $boldyellow
cecho "Wordpress Admin Pass: $WPADMINPASS" $boldyellow
cecho "Wordpress Admin Email: $WPADMINEMAIL" $boldyellow
if [[ "$setdisplayname" = [yY] ]]; then
  cecho "Wordpress Admin Display Name: $WPADMIN_DISPLAYNAME" $boldyellow
fi

if [[ "$disablepwdprotect" != [yY] ]]; then
  if [[ -f /usr/local/nginx/conf/htpasswd.sh && -f /home/nginx/domains/$vhostname/htpasswd_wplogin ]]; then
    echo  
    cecho "Wordpress wp-login.php password protection info:" $boldyellow
    cecho "wp-login.php protection file /home/nginx/domains/$vhostname/htpasswd_wplogin" $boldyellow
    cecho "wp-login.php protection Username: $HTUSER" $boldyellow
    cecho "wp-login.php protection Password: $HTPASS" $boldyellow
    cecho "${wp_scheme}://${HTUSER}:${HTPASS}@${vhostname}${WPSUBDIR}/wp-login.php" $boldyellow
    echo
    cecho "Resetting wp-login.php protection:" $boldyellow
    cecho "Step 1. remove protection file at /home/nginx/domains/$vhostname/htpasswd_wplogin" $boldyellow
    cecho "     rm -rf /home/nginx/domains/$vhostname/htpasswd_wplogin" $boldyellow
    cecho "Step 2. run command:" $boldyellow
    cecho "     /usr/local/nginx/conf/htpasswd.sh create /home/nginx/domains/$vhostname/htpasswd_wplogin YOURUSERNAME YOURPASSWORD" $boldyellow
    cecho "Step 3. restart Nginx + PHP-FPM services" $boldyellow
    cecho "     nprestart" $boldyellow
  fi
elif [[ "$disablepwdprotect" = [yY] ]]; then
    # disable wp-login.php password protection if user opts to do so
    sed -i "s|auth_basic \"Private\"|#auth_basic \"Private\"|" /usr/local/nginx/conf/conf.d/$vhostname.conf >/dev/null 2>&1
    sed -i "s|auth_basic_user_file \/home\/nginx\/domains\/$vhostname\/htpasswd_wplogin|#auth_basic_user_file \/home\/nginx\/domains\/$vhostname\/htpasswd_wplogin|" /usr/local/nginx/conf/conf.d/$vhostname.conf >/dev/null 2>&1
    if [[ "$vhostssl" = [yY] ]] || [[ "$vhostssl" = 'le' ]] || [[ "$vhostssl" = 'led' ]] || [[ "$vhostssl" = 'lelive' ]] || [[ "$vhostssl" = 'lelived' ]]; then
      sed -i "s|auth_basic \"Private\"|#auth_basic \"Private\"|" /usr/local/nginx/conf/conf.d/$vhostname.ssl.conf >/dev/null 2>&1
      sed -i "s|auth_basic_user_file \/home\/nginx\/domains\/$vhostname\/htpasswd_wplogin|#auth_basic_user_file \/home\/nginx\/domains\/$vhostname\/htpasswd_wplogin|" /usr/local/nginx/conf/conf.d/$vhostname.ssl.conf >/dev/null 2>&1
    fi
    cmservice nginx reload || wp_reload_rc=1
fi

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
cecho "------------------------------------------------------------" $boldgreen
cecho "To complete setup:" $boldyellow
if [[ "$wpscache" = [nN] ]]; then
  cecho "  1. Enable Permalinks (DO NOT use links with .html extensions for performance reasons) i.e. /%post_id%/%postname%/
  2. Settings Menu > Cache Enabler set options and hit Save Changes (https://community.centminmod.com/threads/15039/)
  3. Settings Menu > Optimus set options and hit Save Changes
  4. Appearance > Theme Options (Responsive theme) > Home Page nav bar > Uncheck Overrides Wordpress front page option"
  if [[ "$WPPLUGINS_ALL" = [yY] ]]; then
  cecho "5. WP Security Menu > Settings > Check All except Enable Live Traffic tool and hit Update settings
  6. Settings Menu > Updates Notifier and setup your notify email address and cronjob (save and test button to check)
  7. Settings Mnenu > Autoptimize and check Optimize HTML, JavaScript and CSS options (show advanced settings)
  8. Settings Menu > Limit Login Attempts and configure as desired or leave as defaults
  9. Sucuri Security Menu and top left click Generate API key for your domain/email and configure your Settings tab
  10. WP-Optimize Menu and configure as needed
  11. Memory Usage Menu > Settings and adjust accordingly
  12. GTmetrix Menu > setup and register your GTmetrix Account and API Key
  13. go-newrelic plugin installed but not activated read https://wordpress.org/plugins/go-newrelic/installation/
  14. Tools > P3 Plugin Profiler > Start Scan to profile all your plugins
  15. Plugins > Query Monitor is disabled by default, enable to check MySQL query stats
  16. Plugins > DB Cache Reloaded disabled by default unsure if works with Wordpress 4.x ?
  17. Seo Menu (Yoast SEO) > configure accordingly
  18. Settings > UpdraftPlus Backups > Settings set file/database backup intervals & optional backup to remote storage
  19. Analytics > Settings > configure your Google Analytics UA Code" $boldyellow
  fi
  cecho "------------------------------------------------------------" $boldgreen
elif [[ "$wpscache" = [yY] ]]; then
  cecho "  1. Enable Permalinks (DO NOT use links with .html extensions for performance reasons) i.e. /%post_id%/%postname%/
  2. Settings Menu > Super Cache > Easy tab and enable it by checking Caching On (Recommended) and hit Update Status
  3. Advance tab & check Cache Delivery Method = Expert to serve cache files & Don’t cache pages with GET parameters and Known User and enabling Tracking Parameters. 
    (Recommended), Cache rebuild for anonymous users, clear all cache when a post or page updated & hit Update Status
  4. Appearance > Theme Options (Responsive theme) > Home Page nav bar > Uncheck Overrides Wordpress front page option"
  if [[ "$WPPLUGINS_ALL" = [yY] ]]; then
  cecho "
  5. WP Security Menu > Settings > Check All except Enable Live Traffic tool and hit Update settings
  6. Settings Menu > Updates Notifier and setup your notify email address and cronjob (save and test button to check)
  7. Settings Mnenu > Autoptimize and check Optimize HTML, JavaScript and CSS options (show advanced settings)
  8. Settings Menu > Limit Login Attempts and configure as desired or leave as defaults
  9. Sucuri Security Menu and top left click Generate API key for your domain/email and configure your Settings tab
  10. WP-Optimize Menu and configure as needed
  11. Memory Usage Menu > Settings and adjust accordingly
  12. GTmetrix Menu > setup and register your GTmetrix Account and API Key
  13. go-newrelic plugin installed but not activated read https://wordpress.org/plugins/go-newrelic/installation/
  14. Tools > P3 Plugin Profiler > Start Scan to profile all your plugins
  15. Plugins > Query Monitor is disabled by default, enable to check MySQL query stats
  16. Plugins > DB Cache Reloaded disabled by default unsure if works with Wordpress 4.x ?
  17. Seo Menu (Yoast SEO) > configure accordingly
  18. Settings > UpdraftPlus Backups > Settings set file/database backup intervals & optional backup to remote storage
  19. Analytics > Settings > configure your Google Analytics UA Code" $boldyellow
  fi
  cecho "------------------------------------------------------------" $boldgreen
elif [[ "$wpscache" = 'redis' ]]; then
  cecho "  1. Enable Permalinks (DO NOT use links with .html extensions for performance reasons) i.e. /%post_id%/%postname%/
  2. Settings Menu > Nginx Helper Enable Purging set Caching Method to Redis Cache, & set Purging Conditions
  3. Settings Menu > CDN Enabler and set CDN up or disable plugin
  4. Appearance > Theme Options (Responsive theme) > Home Page nav bar > Uncheck Overrides Wordpress front page option"
  if [[ "$WPPLUGINS_ALL" = [yY] ]]; then
  cecho "5. WP Security Menu > Settings > Check All except Enable Live Traffic tool and hit Update settings
  6. Settings Menu > Updates Notifier and setup your notify email address and cronjob (save and test button to check)
  7. Settings Mnenu > Autoptimize and check Optimize HTML, JavaScript and CSS options (show advanced settings)
  8. Settings Menu > Limit Login Attempts and configure as desired or leave as defaults
  9. Sucuri Security Menu and top left click Generate API key for your domain/email and configure your Settings tab
  10. WP-Optimize Menu and configure as needed
  11. Memory Usage Menu > Settings and adjust accordingly
  12. GTmetrix Menu > setup and register your GTmetrix Account and API Key
  13. go-newrelic plugin installed but not activated read https://wordpress.org/plugins/go-newrelic/installation/
  14. Tools > P3 Plugin Profiler > Start Scan to profile all your plugins
  15. Plugins > Query Monitor is disabled by default, enable to check MySQL query stats
  16. Plugins > DB Cache Reloaded disabled by default unsure if works with Wordpress 4.x ?
  17. Seo Menu (Yoast SEO) > configure accordingly
  18. Settings > UpdraftPlus Backups > Settings set file/database backup intervals & optional backup to remote storage
  19. Analytics > Settings > configure your Google Analytics UA Code" $boldyellow
  fi
  cecho "------------------------------------------------------------" $boldgreen
elif [[ "$wpscache" = 'fastcgicache' ]]; then
  cecho "  1. Enable Permalinks (DO NOT use links with .html extensions for performance reasons) i.e. /%post_id%/%postname%/
  2. Settings Menu > Nginx Helper set options and hit Save All Changes
  3. Settings Menu > Autoptimize Main Tab set options and hit Save Changes
  4. Settings Menu > Autoptimize Extra Tab set options and hit Save Changes"
  if [[ "$WPPLUGINS_ALL" = [yY] ]]; then
  cecho "5. WP Security Menu > Settings > Check All except Enable Live Traffic tool and hit Update settings
  6. Settings Menu > Updates Notifier and setup your notify email address and cronjob (save and test button to check)
  7. Settings Mnenu > Autoptimize and check Optimize HTML, JavaScript and CSS options (show advanced settings)
  8. Settings Menu > Limit Login Attempts and configure as desired or leave as defaults
  9. Sucuri Security Menu and top left click Generate API key for your domain/email and configure your Settings tab
  10. WP-Optimize Menu and configure as needed
  11. Memory Usage Menu > Settings and adjust accordingly
  12. GTmetrix Menu > setup and register your GTmetrix Account and API Key
  13. go-newrelic plugin installed but not activated read https://wordpress.org/plugins/go-newrelic/installation/
  14. Tools > P3 Plugin Profiler > Start Scan to profile all your plugins
  15. Plugins > Query Monitor is disabled by default, enable to check MySQL query stats
  16. Plugins > DB Cache Reloaded disabled by default unsure if works with Wordpress 4.x ?
  17. Seo Menu (Yoast SEO) > configure accordingly
  18. Settings > UpdraftPlus Backups > Settings set file/database backup intervals & optional backup to remote storage
  19. Analytics > Settings > configure your Google Analytics UA Code" $boldyellow
  fi
  cecho "------------------------------------------------------------" $boldgreen
fi
exit "${wp_reload_rc:-0}"
} 2>&1 | tee "$wp_info_log"
wp_info_rc=("${PIPESTATUS[@]}")
[[ "${wp_info_rc[0]}" = 0 ]] || INSTALL_SITE=failed
[[ "${wp_info_rc[1]}" = 0 ]] || INSTALL_LOG=failed
wp_mail_subject="${vhostname} Wordpress Installed"
if [[ "$INSTALL_SITE" != ok || "$INSTALL_APP" != ok ]]; then
  wp_mail_subject="${vhostname} Wordpress Install FAILED"
elif [[ "$INSTALL_TLS" = failed || "$INSTALL_PART" != ok ]]; then
  wp_mail_subject="${vhostname} Wordpress Installed, but not complete"
fi
if [ -f /usr/sbin/sendmail ]; then
sendmail -i $WPADMINEMAIL <<END
From: $WPADMINEMAIL_FROM
To: $WPADMINEMAIL
Subject: ${wp_mail_subject} $(date)

$(cat "$wp_info_log")

END
else
cat -v "$wp_info_log" | /usr/bin/tr -cd '\11\12\15\40-\176' | perl -pe 's/\x1b.*?[mGKH]//g' | dos2unix | mail -r $WPADMINEMAIL_FROM -s "${wp_mail_subject} `date`" $WPADMINEMAIL
fi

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

# make sure all wordpress installed files are owned by nginx user/group
chown -R nginx:nginx /home/nginx/domains/${vhostname}/public

echo
cecho "-------------------------------------------------------------" $boldyellow
if [[ "$INSTALL_SITE" = ok && "$INSTALL_APP" = ok ]]; then
  cecho "vhost for $vhostname wordpress setup successfully" $boldwhite
else
  cecho "vhost for $vhostname wordpress setup FAILED" $boldyellow
fi
cecho "$vhostname setup info log saved at: " $boldwhite
cecho "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost.log" $boldwhite
cecho "-------------------------------------------------------------" $boldyellow
cecho "wpinfo.sh script saved at:" $boldwhite
cecho "/usr/local/nginx/conf/wpincludes/${vhostname}/wpinfo.sh" $boldwhite
cecho "-------------------------------------------------------------" $boldyellow
echo ""
if [[ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost.log" ]]; then
  # populate plain text logs for QR Code generation
  touch "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins.log"  
if [[ "$PUREFTPD_DISABLED" = [nN] && "$INSTALL_FTP" = ok ]]; then
  touch "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-ftp.log"
cat >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-ftp.log" <<EOF
FTP hostname: $CNIP
FTP port: 21
FTP mode: FTP (explicit SSL)
FTP Passive (PASV): ensure is checked/enabled
FTP username: $ftpuser
FTP password: $ftppass
EOF
fi
cat >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins.log" <<EOF
Wordpress Info
domain: $vhostname
DB Name: $DB
DB User: $DBUSER
DB Pass: $DBPASS
Admin User: $WPADMINUSER
Admin Pass: $WPADMINPASS
Admin Email: $WPADMINEMAIL
EOF
if [[ "$setdisplayname" = [yY] ]]; then
cat >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins.log" <<EOF
Wordpress Admin Display Name: $WPADMIN_DISPLAYNAME
EOF
fi
if [[ "$disablepwdprotect" != [yY] ]]; then
  if [[ -f /usr/local/nginx/conf/htpasswd.sh && -f /home/nginx/domains/$vhostname/htpasswd_wplogin ]]; then
    touch "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    echo  >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    echo "wp-login.php password protection info:" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    echo "wp-login.php protection file /home/nginx/domains/$vhostname/htpasswd_wplogin" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    echo "wp-login.php protection Username: $HTUSER" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    echo "wp-login.php protection Password: $HTPASS" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    echo "${wp_scheme}://${HTUSER}:${HTPASS}@${vhostname}${WPSUBDIR}/wp-login.php" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    # echo >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    # echo "Resetting wp-login.php protection:" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    # echo "Step 1. remove protection file at /home/nginx/domains/$vhostname/htpasswd_wplogin" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    # echo "     rm -rf /home/nginx/domains/$vhostname/htpasswd_wplogin" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    # echo "Step 2. run command:" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    # echo "     /usr/local/nginx/conf/htpasswd.sh create /home/nginx/domains/$vhostname/htpasswd_wplogin YOURUSERNAME YOURPASSWORD" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    # echo "Step 3. restart Nginx + PHP-FPM services" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
    # echo "     nprestart" >> "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log"
  fi
fi
  if [[ "$QRCODE" = [yY] && -f /usr/bin/qrencode ]]; then
    if [[ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log" ]]; then
      echo
      echo "wp-login.php HTTP Password login details QR Code"
      echo
      cat -v "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-http-pass.log" | \qrencode -t ansiutf8
    fi
    if [[ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-ftp.log" ]]; then
      echo
      echo "Pure-FTPD FTP login details QR Code"
      echo
      cat -v "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins-ftp.log" | \qrencode -t ansiutf8
    fi
    if [[ -f "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins.log" ]]; then
      echo
      echo "Wordpress login details QR Code"
      echo
      cat -v "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_wordpress_addvhost_${vhostname}-logins.log" | \qrencode -t ansiutf8
    fi
    echo
  fi
fi
if [[ "$wp_absent" = y ]]; then
  # site_install_leftovers shows the commands for a site that failed too
  if [[ "$INSTALL_SITE" = ok ]]; then
    cecho "Error: WordPress was not installed on $vhostname, see the messages above" $boldyellow
    cecho "fix the cause, then delete this unfinished site and run the install again:" $boldyellow
    echo " /root/tools/wp_uninstall_${vhostname}.sh"
    cecho "this script does not delete the database $DB, to delete it too:" $boldyellow
    echo " ${ALIAS_MYSQLADMIN} drop $DB"
  fi
elif [[ "$wp_ce_failed" = [yY] ]]; then
  cecho "Error: Cache Enabler setup failed, $vhostname runs without the page cache" $boldyellow
  cecho "fix the cause, then run: centmin-cli.sh wpcache migrate $vhostname" $boldyellow
fi

else

echo ""
cecho "-------------------------------------------------------------" $boldyellow
cecho "vhost for $vhostname already exists" $boldwhite
cecho "/home/nginx/domains/$vhostname already exists" $boldwhite
cecho "-------------------------------------------------------------" $boldyellow
echo ""
return 1

fi

}
