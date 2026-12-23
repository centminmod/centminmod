nginx_ssl_cert_cache() {
  # https://nginx.org/en/docs/http/ngx_http_ssl_module.html#ssl_certificate_cache
  # https://blog.nginx.org/blog/optimizing-resource-usage-for-complex-ssl-configurations

if [[ "$NGINX_SSL_CACHE_COUNT" && "$NGINX_SSL_CACHE_TTLS" && "$NGINX_SSL_CACHE" = [yY] && "$DETECT_NGXVER" -ge '1027004' ]]; then
cat > "/usr/local/nginx/conf/nginx_ssl_cert_cache.conf" <<EIF
ssl_certificate_cache max=$NGINX_SSL_CACHE_COUNT inactive=20s valid=${NGINX_SSL_CACHE_TTLS};
EIF
elif [[ "$NGINX_SSL_CACHE_COUNT" && ! "$NGINX_SSL_CACHE_TTLS" && "$NGINX_SSL_CACHE" = [yY] && "$DETECT_NGXVER" -ge '1027004' ]]; then
cat > "/usr/local/nginx/conf/nginx_ssl_cert_cache.conf" <<EIF
ssl_certificate_cache max=$NGINX_SSL_CACHE_COUNT inactive=20s valid=1m;
EIF
elif [[ ! "$NGINX_SSL_CACHE_COUNT" && "$NGINX_SSL_CACHE_TTLS" = [yY] && "$DETECT_NGXVER" -ge '1027004' ]]; then
cat > "/usr/local/nginx/conf/nginx_ssl_cert_cache.conf" <<EIF
ssl_certificate_cache max=1000 inactive=20s valid=${NGINX_SSL_CACHE_TTLS};
EIF
elif [[ "$NGINX_SSL_CACHE" = [yY] && "$DETECT_NGXVER" -ge '1027004' ]]; then
cat > "/usr/local/nginx/conf/nginx_ssl_cert_cache.conf" <<EIF
ssl_certificate_cache max=1000 inactive=20s valid=1m;
EIF
fi

  # fresh installs run this before nginx.conf is copied
  [ -f /usr/local/nginx/conf/nginx.conf ] || return 0
  NGINX_SSL_CERT_CACHE_INCLUDECHECK=$(grep '/usr/local/nginx/conf/nginx_ssl_cert_cache.conf' /usr/local/nginx/conf/nginx.conf)

  if [[ "$NGINX_SSL_CACHE" = [yY] && "$DETECT_NGXVER" -ge '1027004' ]]; then
    if [[ -z "$NGINX_SSL_CERT_CACHE_INCLUDECHECK" && -f /usr/local/nginx/conf/nginx_ssl_cert_cache.conf ]]; then
          sed -i 's/http {/http { \n include \/usr\/local\/nginx\/conf\/nginx_ssl_cert_cache.conf;/g' /usr/local/nginx/conf/nginx.conf
    fi
      sed -i 's|^ #include \/usr\/local\/nginx\/conf\/nginx_ssl_cert_cache.conf;| include \/usr\/local\/nginx\/conf\/nginx_ssl_cert_cache.conf;|g' /usr/local/nginx/conf/nginx.conf
  else
    sed -i 's|^ include \/usr\/local\/nginx\/conf\/nginx_ssl_cert_cache.conf;| #include \/usr\/local\/nginx\/conf\/nginx_ssl_cert_cache.conf;|g' /usr/local/nginx/conf/nginx.conf
  fi
}

angie_console_setup() {
  if [[ ! -d /usr/share/angie-console-light/html ]]; then
    echo
    echo "Setup angie console"
    pushd "$DIR_TMP"
    wget https://download.angie.software/files/angie-console-light/angie-console-light-1.2.1.tar.gz
    tar xzf angie-console-light-1.2.1.tar.gz
    cd angie-console-light-1.2.1
    mkdir -p /usr/share/angie-console-light
    \cp -af html /usr/share/angie-console-light
    popd
    echo "Setup angie console completed"
  else
    echo "$DIR_TMP/angie-console-light-1.2.1.tar.gz found"
  fi
  if [ ! -f /usr/local/nginx/conf/angie-console-light.conf ]; then
cat > /usr/local/nginx/conf/angie-console-light.conf <<EOF
location /console/ {
    allow 127.0.0.1;
    #allow your_isp_ip_address;
    deny all;

    alias /usr/share/angie-console-light/html/;
    index index.html;

    location /console/api/ {
        api /status/;
    }
}
EOF
    echo "Created /usr/local/nginx/conf/angie-console-light.conf include file"
    echo "include /usr/local/nginx/conf/angie-console-light.conf;"
    echo
  fi
}

checksec_nginx() {
  checksec_check
  checksec_ngxlibs_dir=/usr/local/nginx-dep/lib
  if [ -d "${checksec_ngxlibs_dir}" ]; then
    find $checksec_ngxlibs_dir -name "*.so" | while read ngxlib; do
      if [ -f "${ngxlib}" ]; then
        if [ -f /usr/local/bin/checksec ]; then
          checksec file "${ngxlib}" --output json 2>/dev/null | jq -r
        fi
      fi
    done
  fi
  checksec_openssllibs_dir=/opt/openssl/lib
  if [ -d "${checksec_openssllibs_dir}" ]; then
    find $checksec_openssllibs_dir -name "*.so" | while read openssllib; do
      if [ -f "${openssllib}" ]; then
        if [ -f /usr/local/bin/checksec ]; then
          checksec file "${openssllib}" --output json 2>/dev/null | jq -r
        fi
      fi
    done
  fi
  checksec_opensslquiclibs_dir=/opt/openssl-quic/lib
  if [ -d "${checksec_opensslquiclibs_dir}" ]; then
    find $checksec_opensslquiclibs_dir -name "*.so" | while read opensslquiclib; do
      if [ -f "${opensslquiclib}" ]; then
        if [ -f /usr/local/bin/checksec ]; then
          checksec file "${opensslquiclib}" --output json 2>/dev/null | jq -r
        fi
      fi
    done
  fi
  checksec_ngxmodules_dir=/usr/local/nginx/modules
  if [ -d "${checksec_ngxmodules_dir}" ]; then
    find $checksec_ngxmodules_dir -name "*.so" | while read ngxmodules; do
      if [ -f "${ngxmodules}" ]; then
        if [ -f /usr/local/bin/checksec ]; then
          checksec file "${ngxmodules}" --output json 2>/dev/null | jq -r
        fi
      fi
    done  
  fi
}

nginx_vhost_files() {
  # conf.d vhosts an nginx upgrade may edit: regular files only. sed -i would
  # replace a symlink with a regular file, and the rollback snapshot does not
  # hold the file a symlink points to
  find /usr/local/nginx/conf/conf.d -maxdepth 1 -type f -name '*.conf' | sort
}

# nginx 1.25.0 and older have no http2 directive. New HTTPS vhosts have the IPv6
# listen line, or an empty line, between listen and http2 on; so move http2 back
# to the ssl listen lines of a vhost which still has http2 on;
nginx_httptwo_on_revert() {
  local f
  for f in "$@"; do
    [[ -f "$f" ]] || continue
    grep -qE '^[[:space:]]*http2[[:space:]]+on[[:space:]]*;' "$f" || continue
    sed -i -E '/^[^#]*http2/b; s/^([[:space:]]*(server[[:space:]]*\{[[:space:]]*)?listen[[:space:]]+([^;[:space:]]*:)?[0-9]+[[:space:]]([^;]*[[:space:]])?ssl)([[:space:];])/\1 http2\5/' "$f"
    sed -i -E '/^[[:space:]]*http2[[:space:]]+on[[:space:]]*;[[:space:]]*(#.*)?$/d' "$f"
  done
}

nginx_deprecate_httptwo_param() {
  find /usr/local/nginx/conf/conf.d -maxdepth 1 -type l -name '*.conf' | while read -r v; do
      echo "symlinked vhost left unchanged, update it by hand if nginx -t reports it: $v"
  done
  if [[ "$DETECT_NGXVER" -ge '1025001' ]]; then
      echo "Update deprecated listen directive's http2 option in Nginx 1.25.1+"
      for v in $(nginx_vhost_files); do
          echo "$v";
          grep -E -n 'listen .*http2' $v;
          echo "---";
          sed -i '/^[[:space:]]*#/!s|listen 443 ssl http2;|listen 443 ssl;\n  http2 on;|g' $v
          sed -i '/^[[:space:]]*#/!s|listen\s*\[::\]:443\s*ssl\s*http2;|listen [::]:443 ssl;|g' $v
          sed -i '/^[[:space:]]*#/!s|listen 443 ssl http2 reuseport;|listen 443 ssl reuseport;\n  http2 on;|g' $v
          grep -E -n 'listen 443 ssl|http2 on' $v;
      done
      echo
  elif [[ "$DETECT_NGXVER" -le '1025000' ]]; then
      echo "Revert listen directive's http2 option for Nginx 1.25.0 and below"
      for v in $(nginx_vhost_files); do
          echo "$v";
          grep -E -n 'listen 443 ssl|http2 on' $v;
          echo "---";
          nginx_httptwo_on_revert $v
          sed -i '/^[[:space:]]*#/!s|listen\s*\[::\]:443\s*ssl;|listen [::]:443 ssl http2;|g' $v
          grep -E -n 'listen .*http2' $v;
      done
      echo
  fi
}

nginx_deprecate_httptwo_param_fix() {
  if [[ "$DETECT_NGXVER_INITIAL_INSTALL" -ge '1025001' ]]; then
      echo "Update deprecated listen directive's http2 option in Nginx 1.25.1+"
      for v in "$(ls /usr/local/nginx/conf/conf.d/*.conf)"; do
          echo "$v";
          grep -E -n 'listen .*http2' $v;
          echo "---";
          sed -i '/^[[:space:]]*#/!s|listen 443 ssl http2;|listen 443 ssl;\n  http2 on;|g' $v
          sed -i '/^[[:space:]]*#/!s|listen\s*\[::\]:443\s*ssl\s*http2;|listen [::]:443 ssl;|g' $v
          sed -i '/^[[:space:]]*#/!s|listen 443 ssl http2 reuseport;|listen 443 ssl reuseport;\n  http2 on;|g' $v
          grep -E -n 'listen 443 ssl|http2 on' $v;
      done
      echo
  elif [[ "$DETECT_NGXVER_INITIAL_INSTALL" -le '1025000' ]]; then
      echo "Revert listen directive's http2 option for Nginx 1.25.0 and below"
      for v in "$(ls /usr/local/nginx/conf/conf.d/*.conf)"; do
          echo "$v";
          grep -E -n 'listen 443 ssl|http2 on' $v;
          echo "---";
          sed -i '/listen 443 ssl;/N; /^[[:space:]]*#/!s|listen 443 ssl;\n  http2 on;|listen 443 ssl http2;|' $v
          sed -i '/listen 443 ssl reuseport;/N; /^[[:space:]]*#/!s|listen 443 ssl reuseport;\n  http2 on;|listen 443 ssl http2 reuseport;|' $v
          sed -i '/^[[:space:]]*#/!s|listen\s*\[::\]:443\s*ssl;|listen [::]:443 ssl http2;|g' $v
          grep -E -n 'listen .*http2' $v;
      done
      echo
  fi
}

# nginx 1.25.1+ deprecates the listen directive's http2 parameter. New HTTPS vhosts
# (menu 2, menu 22) drop it from LISTENOPT and DEDI_LISTEN_HTTPS_V6 and get
# "http2 on;" ($HTTPTWO_ON) instead. Safe to call more than once. Existing vhosts
# are migrated by nginx_deprecate_httptwo_param() during nginx upgrades.
# Same function in tools/nv.sh and addons/acmetool.sh.
nginx_httptwo_directive() {
  if [[ "$(nginx -v 2>&1 | awk -F '/' '{print $2}' | awk '{print $1}' | awk -F '.' '{printf "%d%03d%03d\n", $1, $2, $3}')" -ge '1025001' ]]; then
    if [[ "$LISTENOPT" = *http2* ]]; then
      LISTENOPT="${LISTENOPT/ http2/}"
      HTTPTWO_ON='http2 on;'
    fi
    DEDI_LISTEN_HTTPS_V6="${DEDI_LISTEN_HTTPS_V6/ http2/}"
  else
    HTTPTWO_ON=''
  fi
}

# nginx upgrades (menu 4, centmin-cli.sh nginxupgrade, tools/autoupdate.sh):
# move conf.d vhosts still on an old ssl_buffer_size default (1369, or 4k
# from 060bdd8b) to 16k. 16k doubled HTTPS throughput for a 139 KB cached
# page vs 4k, and a TTFB lab found no first-byte cost.
# Custom values and commented lines are left alone. Symlinks are skipped
# here and in menu 4's other vhost loops (nginx_vhost_files).
# Runs before menu 4's nginx -t, so a failed check restores the conf
# snapshot. NGINX_ALLOWOVERRIDE='n' skips it.
nginx_sslbuffer_default_update() {
  [[ "$NGINX_ALLOWOVERRIDE" = [yY] ]] || return 0
  local v re='^[[:space:]]*ssl_buffer_size[[:space:]]+(1369|4k);'
  for v in /usr/local/nginx/conf/conf.d/*.conf; do
    [[ -f "$v" ]] || continue
    grep -qE "$re" "$v" || continue
    if [[ -L "$v" ]]; then
      echo "ssl_buffer_size 1369/4k left in symlinked vhost, update by hand: $v"
      continue
    fi
    if sed -i -E 's/^([[:space:]]*)ssl_buffer_size[[:space:]]+(1369|4k);/\1ssl_buffer_size 16k;/' "$v"; then
      echo "ssl_buffer_size 1369/4k -> 16k: $v"
    else
      echo "WARNING: could not update ssl_buffer_size in $v"
    fi
  done
  return 0
}

# nginx upgrades (menu 4, centmin-cli.sh nginxupgrade, tools/autoupdate.sh):
# comment out fastcgi_keep_conn on in menu 22 WordPress fastcgi_cache vhosts.
# With it on, TCP PHP-FPM stalled ~45 ms per request, and it is the
# precondition for PHP CVE-2026-129289 (PHP-FPM request smuggling).
# Commented lines and symlinks are left alone. Each changed file is copied to
# ${NGINXBACKUPDIR:-/usr/local/nginxbackup}/fastcgi-keepconn first.
# NGINX_ALLOWOVERRIDE='n' skips it.
nginx_wp_fastcgi_keepconn_update() {
  [[ "$NGINX_ALLOWOVERRIDE" = [yY] ]] || return 0
  local f d bak re='^[[:space:]]*fastcgi_keep_conn[[:space:]]+on;'
  bak="${NGINXBACKUPDIR:-/usr/local/nginxbackup}/fastcgi-keepconn"
  for f in /usr/local/nginx/conf/wpincludes/*/php-fastcgicache.conf; do
    [[ -f "$f" ]] || continue
    grep -qE "$re" "$f" || continue
    if [[ -L "$f" ]]; then
      echo "fastcgi_keep_conn on left in symlinked file, update by hand: $f"
      continue
    fi
    d=$(basename "$(dirname "$f")")
    if ! { mkdir -p "$bak" && cp -a "$f" "$bak/${d}-php-fastcgicache.conf.$(date +%d%m%y-%H%M%S)"; }; then
      echo "WARNING: could not back up $f, left unchanged"
      continue
    fi
    if sed -i -E 's/^([[:space:]]*)fastcgi_keep_conn[[:space:]]+on;/\1#fastcgi_keep_conn on;/' "$f"; then
      echo "fastcgi_keep_conn on -> off: $f"
    else
      echo "WARNING: could not update fastcgi_keep_conn in $f"
    fi
  done
  return 0
}

# NGINX_PQ_GROUPS helpers: begin (tools/nginx_crypto_check.sh pq and
# tools/test-nginx-pq-groups.py extract this block between the markers)
# NGINX_PQ_GROUPS='y' (default 'n', but 'y' on EL10 via centmin.sh):
# post-quantum key exchange for nginx on EL9.7+. EL9's DEFAULT crypto policy
# leaves the hybrid ML-KEM groups out, so nginx's default
# 'ssl_ecdh_curve auto' offers none, even with OpenSSL 3.5.
# This keeps one marked ssl_ecdh_curve line in nginx.conf's http {} block: the
# hybrids first (X25519MLKEM768 required, so a library without it fails
# nginx -t instead of silently dropping it), then EL9 DEFAULT's classical
# groups in the same order. The line is added only when nginx runs with the
# system OpenSSL 3.5+, the policy is the unmodified EL9 DEFAULT with FIPS off
# and no other group setting exists, and it is removed again, even with
# NGINX_ALLOWOVERRIDE='n', when any of that changes. A commented-out copy
# means "leave it off"; an edited or moved copy is the user's and is only
# reported. EL10.1+ needs no line: its DEFAULT policy prefers X25519MLKEM768
# and 'ssl_ecdh_curve auto' follows the policy. On EL10, 'y' only prints the
# state (nginx_pq_groups_el10_status) and never adds the line; a line left
# from EL9 is removed. Menu 4 calls it before run_after_nginx_upgrade, so a
# failure takes the install-stage rollback, and the fresh install before
# run_after_nginx_install.
# nginx.conf is only ever replaced by renaming a checked copy over it. Returns
# 1 only when nginx.conf cannot be read or a needed removal failed. Do not call
# it from nginx_upgrade_restore: tools/autoupdate.sh extracts only that function.
nginx_pq_groups_line() {
  echo 'ssl_ecdh_curve X25519MLKEM768:?SecP256r1MLKEM768:?SecP384r1MLKEM1024/?X25519:?secp256r1:?X448:?secp521r1:?secp384r1:?ffdhe2048:?ffdhe3072:?ffdhe4096:?ffdhe6144:?ffdhe8192; # centminmod-pq-groups'
}

# nginx_pq_groups_awk scan|add|remove FILE. scan prints the ownership state
# (none, managed, duplicate, optout or user) and the number of anchor lines:
# 'include /usr/local/nginx/conf/ssl_include.conf;' alone on a line directly
# in http {}. add and remove print FILE with the managed line inserted after
# the anchor, or with every managed line dropped. Only lines that start at a
# directive boundary, outside quoted strings, count as directives; block
# tracking as in tools/fail2ban.sh ngx_http_inc; a trailing CR is ignored and
# kept on the inserted line.
nginx_pq_groups_awk() {
  awk -v mode="$1" -v fixed="$(nginx_pq_groups_line)" '
    BEGIN { anc = "^include[ \t]+/usr/local/nginx/conf/ssl_include[.]conf[ \t]*;[ \t]*(#.*)?$" }
    {
      line = $0
      l = line; cr = sub(/\r$/, "", l) ? "\r" : ""
      t = l; sub(/^[ \t]+/, "", t); sub(/[ \t]+$/, "", t)
      inq = (q != "")
      top = (!inq && stmt ~ /^[ \t]*$/)
      http1 = (top && depth == 1 && blk[1] == "http")
      skip = 0
      if (index(l, "centminmod-pq-groups")) {
        if (http1 && t == fixed) { managed++; skip = (mode == "remove") }
        else if (!inq && t ~ /^#/) commented++
        else other++
      }
      n = length(l)
      for (i = 1; i <= n; i++) {
        c = substr(l, i, 1)
        if (q != "") {
          if (c == "\\") i++
          else if (c == q) q = ""
          continue
        }
        if (c == "\"" || c == "\047") { q = c; stmt = stmt "x"; continue }
        if (c == "#") break
        if (c == "{") {
          w = stmt; sub(/^[ \t]+/, "", w); sub(/[ \t].*/, "", w)
          depth++
          blk[depth] = w
          stmt = ""
        } else if (c == "}") {
          if (depth > 0) depth--
          stmt = ""
        } else if (c == ";") {
          stmt = ""
        } else {
          stmt = stmt c
        }
      }
      stmt = stmt " "
      if (mode != "scan" && !skip) print line
      if (http1 && t ~ anc) {
        anchors++
        if (mode == "add" && !added) { ind = l; sub(/[^ \t].*/, "", ind); print ind fixed cr; added = 1 }
      }
    }
    END {
      if (mode != "scan") exit
      if (other || (managed && commented)) s = "user"
      else if (managed > 1) s = "duplicate"
      else if (managed) s = "managed"
      else if (commented) s = "optout"
      else s = "none"
      print s, anchors + 0
    }' "$2"
}

# Read an nginx -T style dump on stdin and print one tab-separated record per
# marker line (mark) and per complete ssl_ecdh_curve (ecdh) or ssl_conf_command
# (conf) directive, including one split over several lines: file, line,
# kind, value, marked (1 when the directive starts on a marker line).
nginx_pq_groups_dump_scan() {
  awk '
    function emit() {
      if (match(s, /^(ssl_ecdh_curve|ssl_conf_command)[ \t]+/)) {
        v = substr(s, RLENGTH + 1); sub(/[ \t]+$/, "", v)
        print sf "\t" sl "\t" (s ~ /^ssl_ecdh_curve/ ? "ecdh" : "conf") "\t" v "\t" sm
      }
      s = ""
    }
    /^# configuration file .*:$/ { f = $0; sub(/^# configuration file /, "", f); sub(/:$/, "", f); ln = 0; q = ""; s = ""; next }
    {
      ln++
      l = $0; sub(/\r$/, "", l)
      m = index(l, "centminmod-pq-groups") ? 1 : 0
      if (m) { t = l; sub(/^[ \t]+/, "", t); print f "\t" ln "\tmark\t" ((q == "" && t ~ /^#/) ? "commented" : "active") "\t1" }
      n = length(l)
      for (i = 1; i <= n; i++) {
        c = substr(l, i, 1)
        if (q != "") {
          s = s c
          if (c == "\\") { i++; s = s substr(l, i, 1) }
          else if (c == q) q = ""
          continue
        }
        if (c == "#") break
        if (c == ";") { emit(); continue }
        if (c == "{" || c == "}") { s = ""; continue }
        if (s == "" && (c == " " || c == "\t")) continue
        if (s == "") { sf = f; sl = ln; sm = m }
        if (c == "\"" || c == "\047") q = c
        s = s c
      }
      if (s != "") s = s " "
    }'
}

# Print the records for the config nginx loads (nginx -T): 0. When nginx -T
# fails, scan the files under /usr/local/nginx/conf instead: 1. When the scan
# itself fails: 2.
nginx_pq_groups_records() {
  local dump f
  if dump=$(/usr/local/sbin/nginx -T 2>/dev/null); then
    printf '%s\n' "$dump" | nginx_pq_groups_dump_scan || return 2
    return 0
  fi
  find /usr/local/nginx/conf -path /usr/local/nginx/conf/acmevhostbackup -prune -o -type f -name '*.conf' -print0 2>/dev/null |
    while IFS= read -r -d '' f; do printf '# configuration file %s:\n' "$f"; cat -- "$f"; done | nginx_pq_groups_dump_scan || return 2
  return 1
}

# nginx_pq_groups_conflict RECORDS: print the first other key exchange group
# setting (any ssl_ecdh_curve but the managed one in nginx.conf, or an
# ssl_conf_command setting groups); nothing when there is none.
nginx_pq_groups_conflict() {
  printf '%s\n' "$1" | awk -F '\t' -v c=/usr/local/nginx/conf/nginx.conf '
    $3 == "ecdh" && !($5 == 1 && $1 == c) { print "ssl_ecdh_curve set at " $1 ":" $2; exit }
    $3 == "conf" {
      n = tolower($4); gsub(/["\047]/, "", n); split(n, a, /[ \t]+/)
      if (a[1] == "groups" || a[1] == "curves" || (a[1] == "ecdhparameters" && a[2] != "automatic")) {
        print "ssl_conf_command sets key exchange groups at " $1 ":" $2; exit
      }
    }'
}

# nginx_pq_groups_warn RECORDS [NOTE]: report TLS group settings the
# installed nginx rejects (diagnostic only, never edits).
nginx_pq_groups_warn() {
  local v aws=0 major=0 minor=0
  v=$(/usr/local/sbin/nginx -V 2>&1 | sed -n 's/^built with //p' | head -n1)
  [[ "$v" != *AWS-LC* ]] || aws=1
  if [[ "$aws" = 0 && "$v" =~ ^OpenSSL\ ([0-9]+)\.([0-9]+) ]]; then
    major=${BASH_REMATCH[1]} minor=${BASH_REMATCH[2]}
    if [[ "$v" =~ running\ with\ OpenSSL\ ([0-9]+)\.([0-9]+) ]]; then
      major=${BASH_REMATCH[1]} minor=${BASH_REMATCH[2]}
    fi
    if (( major > 3 )); then minor=99; elif (( major < 3 )); then minor=0; fi
  fi
  printf '%s\n' "$1" | awk -F '\t' -v aws="$aws" -v minor="$minor" -v note="${2-}" '
    function w(msg) { if (!hdr++) print "TLS key exchange settings this nginx rejects" note ":"; print "  " $1 ":" $2 ": " msg }
    $3 == "ecdh" && tolower($4) ~ /kyber/ { w("ssl_ecdh_curve names X25519Kyber768Draft00, which current OpenSSL and AWS-LC reject: remove that line") }
    $3 == "ecdh" && $5 == 0 && $4 ~ /\// && minor < 5 { w("ssl_ecdh_curve uses / groups, which need OpenSSL 3.5+") }
    $3 == "ecdh" && $5 == 0 && $4 ~ /\?/ && minor < 3 { w("ssl_ecdh_curve uses ? names, which need OpenSSL 3.3+") }
    $3 == "ecdh" && $5 == 1 && (aws || minor < 5) { w("the NGINX_PQ_GROUPS line needs the system OpenSSL 3.5+: menu 4 removes it while it is the unedited line") }
    $3 == "conf" && aws { w("nginx built with AWS-LC does not support ssl_conf_command: remove that line") }'
}

# Called when menu 4 fails, and by tools/nginx_crypto_check.sh pq: name the
# key exchange settings the installed nginx rejects, if any.
nginx_pq_groups_warnings() {
  local recs note=''
  recs=$(nginx_pq_groups_records) || note=' (nginx -T failed: scan of /usr/local/nginx/conf, may include files nginx does not load)'
  nginx_pq_groups_warn "$recs" "$note"
}

# nginx_pq_groups_lib_unmet "$(nginx -V 2>&1)": print why nginx is not on the
# system OpenSSL 3.5+, nothing when it is. Returns 2 when the only problem is
# a system OpenSSL older than 3.5 (EL10.0, EL9 before 9.7), else 0.
nginx_pq_groups_lib_unmet() {
  local ssl ver
  ssl=$(printf '%s\n' "$1" | sed -n 's/^built with //p' | head -n1)
  case "$ssl" in
    *AWS-LC*|*BoringSSL*|*LibreSSL*|*quic*) echo "nginx is not on the system OpenSSL ($ssl)"; return ;;
    OpenSSL\ 3.*) ;;
    *) echo "nginx is not built with the system OpenSSL 3 (${ssl:-unknown library})"; return ;;
  esac
  if printf '%s\n' "$1" | grep -q -- '--with-openssl='; then
    echo "nginx is built with a source OpenSSL (--with-openssl=)"; return
  fi
  ver=${ssl#*running with OpenSSL }
  [[ "$ver" != "$ssl" ]] || ver=${ssl#OpenSSL }
  ver=${ver%% *}
  [[ "$ver" =~ ^3\.([0-9]+)\. ]] && (( BASH_REMATCH[1] >= 5 )) || { echo "nginx runs with OpenSSL $ver, not 3.5+"; return 2; }
  env -u LD_LIBRARY_PATH ldd /usr/local/sbin/nginx 2>/dev/null | awk '$1 == "libssl.so.3" { print $3 }' | grep -Eqx '/(usr/)?lib64/libssl\.so\.3' || echo "nginx does not load the system libssl.so.3"
  return 0
}

# Print the first unmet condition for the managed line; nothing when all hold.
nginx_pq_groups_unmet() {
  local v reason p fips g lsd
  [[ "$NGINX_PQ_GROUPS" = [yY] ]] || { echo "NGINX_PQ_GROUPS is not 'y'"; return; }
  [[ "$CENTOS_NINE" = 9 ]] || { echo "not EL9 (EL10.1+ needs no change, EL8 needs AWS_LC_SWITCH='y')"; return; }
  v=$(/usr/local/sbin/nginx -V 2>&1) || { echo "nginx -V failed"; return; }
  reason=$(nginx_pq_groups_lib_unmet "$v")
  [[ -z "$reason" ]] || { echo "$reason"; return; }
  p=$(update-crypto-policies --show 2>/dev/null) && [[ "$p" = DEFAULT ]] || { echo "the system crypto policy is ${p:-unknown}, not DEFAULT"; return; }
  fips=$(cat /proc/sys/crypto/fips_enabled 2>/dev/null) && [[ "$fips" = 0 ]] || { echo "FIPS mode is on or unknown"; return; }
  update-crypto-policies --check >/dev/null 2>&1 || { echo "the crypto policy files differ from the generated DEFAULT policy (update-crypto-policies --check)"; return; }
  lsd=$(ls -A /etc/crypto-policies/local.d 2>/dev/null) || { echo "cannot list /etc/crypto-policies/local.d"; return; }
  ! printf '%s\n' "$lsd" | grep -q '^opensslcnf' || { echo "/etc/crypto-policies/local.d has OpenSSL policy overrides"; return; }
  g=$(grep -E '^[[:space:]]*Groups[[:space:]]*=' /etc/crypto-policies/back-ends/opensslcnf.config 2>/dev/null)
  [[ -n "$g" && "$g" != *$'\n'* ]] || { echo "the crypto policy has no single Groups line"; return; }
  g=$(printf '%s\n' "$g" | sed -E 's/^[[:space:]]*Groups[[:space:]]*=[[:space:]]*//; s/[[:space:]]+$//')
  case "$g" in
    '*X25519:secp256r1:X448:secp521r1:secp384r1:ffdhe2048:ffdhe3072:ffdhe4096:ffdhe6144:ffdhe8192') ;;
    *) echo "the crypto policy group list is not the known EL9 DEFAULT ($g)"; return ;;
  esac
}

# EL10: print whether HTTPS vhosts get post-quantum key exchange, as
# "on: ...", "off: ...", "not checked: ..." or "unknown: ...". Read-only: the
# system crypto policy decides, and a policy chosen on purpose (DEFAULT:NO-PQ,
# FIPS, a custom one) is reported, never changed.
nginx_pq_groups_el10_status() {
  local v ssl recs conflict reason rc p g first
  v=$(/usr/local/sbin/nginx -V 2>&1) || { echo "unknown: nginx -V failed"; return; }
  ssl=$(printf '%s\n' "$v" | sed -n 's/^built with //p' | head -n1)
  recs=$(nginx_pq_groups_records)
  [[ "$?" != 2 ]] || { echo "unknown: could not scan the nginx config"; return; }
  conflict=$(nginx_pq_groups_conflict "$recs")
  [[ -z "$conflict" ]] || { echo "set by the nginx config: $conflict, which replaces the default key exchange list"; return; }
  case "$ssl" in
    *AWS-LC*) echo "on: nginx uses AWS-LC, whose default key exchange list includes X25519MLKEM768"; return ;;
    *quic*|OpenSSL\ 1.*) echo "off: nginx uses $ssl, which has no ML-KEM key exchange"; return ;;
  esac
  reason=$(nginx_pq_groups_lib_unmet "$v")
  rc=$?
  if [[ "$rc" = 2 ]]; then
    echo "off: $reason: update the OS (dnf update, EL10.1+ has OpenSSL 3.5), then run ngxrestart"; return
  fi
  [[ -z "$reason" ]] || { echo "not checked: $reason"; return; }
  p=$(update-crypto-policies --show 2>/dev/null)
  p=${p:-unknown}
  g=$(grep -E '^[[:space:]]*Groups[[:space:]]*=' /etc/crypto-policies/back-ends/opensslcnf.config 2>/dev/null)
  [[ -n "$g" && "$g" != *$'\n'* ]] || { echo "unknown: the crypto policy $p has no single Groups line"; return; }
  g=$(printf '%s\n' "$g" | sed -E 's/^[[:space:]]*Groups[[:space:]]*=[[:space:]]*//; s/[[:space:]]+$//')
  [[ "${g,,}" = *mlkem* ]] || { echo "off: the system crypto policy $p has no ML-KEM groups (for example DEFAULT:NO-PQ), left as set"; return; }
  first=${g%%[:/]*}
  first=${first##*[*?]}
  [[ "$(cat /proc/sys/crypto/fips_enabled 2>/dev/null)" != 1 ]] || first="$first (FIPS mode is on: not tested by Centmin Mod)"
  echo "on: the system crypto policy $p offers ML-KEM groups, first $first"
}

# The new line in a throwaway config with a TLS server, which the stock
# HTTP-only config lacks: there nginx -t would never apply ssl_ecdh_curve.
nginx_pq_groups_validate() {
  local d out rc
  d=$(mktemp -d) || return 1
  printf 'pid %s/t.pid;\nerror_log %s/error.log;\nevents {}\nhttp {\n  access_log off;\n  %s\n  server { listen 127.0.0.1:8443 ssl; ssl_reject_handshake on; }\n}\n' \
    "$d" "$d" "$(nginx_pq_groups_line)" > "$d/t.conf"
  out=$(/usr/local/sbin/nginx -t -q -p "$d/" -e "$d/error.log" -c "$d/t.conf" 2>&1)
  rc=$?
  [[ "$rc" = 0 ]] || printf '%s\n' "$out" | tail -n 3
  rm -f "$d/t.conf" "$d/t.pid" "$d/error.log"
  rmdir "$d" 2>/dev/null
  return "$rc"
}

# nginx_pq_groups_edit add|remove: back up nginx.conf, write the change to a
# temp file in the same directory, check it (for an addition with nginx -t),
# then rename it over nginx.conf. 0 when done, 1 when nginx.conf was left
# unchanged.
nginx_pq_groups_edit() {
  local conf=/usr/local/nginx/conf/nginx.conf bakdir bak='' tmp scan state n out
  bakdir="${NGINXBACKUPDIR:-/usr/local/nginxbackup}/pq-groups"
  if ! { mkdir -p "$bakdir" && bak=$(mktemp "$bakdir/nginx.conf.XXXXXX") && cp -p "$conf" "$bak" && cmp -s "$conf" "$bak"; }; then
    echo "WARNING: could not back up $conf to $bakdir, left unchanged"
    [[ -z "$bak" ]] || rm -f "$bak"
    return 1
  fi
  echo "nginx.conf backup: $bak"
  if ! tmp=$(mktemp "/usr/local/nginx/conf/.nginx.conf.pq.XXXXXX"); then
    echo "WARNING: could not create a temp file, $conf left unchanged"
    return 1
  fi
  if ! { nginx_pq_groups_awk "$1" "$bak" > "$tmp" && scan=$(nginx_pq_groups_awk scan "$tmp") && read -r state n <<< "$scan" \
      && { [[ "$1" = add && "$state" = managed ]] || [[ "$1" = remove && "$state" = none ]]; } \
      && chown --reference="$conf" "$tmp" && chmod --reference="$conf" "$tmp"; }; then
    rm -f "$tmp"
    echo "WARNING: could not prepare the change, $conf left unchanged"
    return 1
  fi
  if [[ "$1" = add ]] && ! out=$(/usr/local/sbin/nginx -t -q -c "$tmp" 2>&1); then
    rm -f "$tmp"
    echo "WARNING: nginx -t failed with the post-quantum line, $conf left unchanged:"
    printf '%s\n' "$out" | tail -n 3
    return 1
  fi
  if ! cmp -s "$conf" "$bak"; then
    rm -f "$tmp"
    echo "WARNING: $conf changed during the update, left alone"
    return 1
  fi
  if ! mv -f "$tmp" "$conf"; then
    rm -f "$tmp"
    echo "WARNING: could not rename the new nginx.conf into place, $conf left unchanged"
    return 1
  fi
}

nginx_pq_groups_update() {
  local conf=/usr/local/nginx/conf/nginx.conf scan state anchors reason recs conflict
  # default path: setting off and no marker (or no nginx.conf), nothing to run
  if [[ "$NGINX_PQ_GROUPS" != [yY] ]]; then
    [[ -e "$conf" ]] || return 0
    grep -q 'centminmod-pq-groups' "$conf" 2>/dev/null
    [[ "$?" != 1 ]] || return 0
  fi
  if [[ ! -e "$conf" ]]; then
    echo "NGINX_PQ_GROUPS: $conf not found, nothing changed"
    return 0
  fi
  if [[ -L "$conf" ]]; then
    echo "NGINX_PQ_GROUPS: $conf is a symlink, left alone: edit the file it points to by hand"
    return 0
  fi
  if ! [[ -f "$conf" ]] || ! scan=$(nginx_pq_groups_awk scan "$conf") || ! read -r state anchors <<< "$scan"; then
    echo "ERROR: NGINX_PQ_GROUPS: cannot read $conf"
    return 1
  fi
  reason=$(nginx_pq_groups_unmet)
  case "$state" in
    managed)
      if [[ -z "$reason" ]]; then
        # keep; name any other group setting that overrides it somewhere
        if recs=$(nginx_pq_groups_records); then
          conflict=$(nginx_pq_groups_conflict "$recs")
          [[ -z "$conflict" ]] || echo "NGINX_PQ_GROUPS: note: $conflict, which overrides the post-quantum line there"
        fi
        return 0
      fi
      echo "NGINX_PQ_GROUPS: removing the post-quantum ssl_ecdh_curve line from $conf: $reason"
      nginx_pq_groups_edit remove && return 0
      echo "ERROR: could not remove the '# centminmod-pq-groups' line from $conf"
      return 1 ;;
    duplicate)
      echo "NGINX_PQ_GROUPS: removing duplicate post-quantum ssl_ecdh_curve lines from $conf"
      nginx_pq_groups_edit remove && return 0
      echo "ERROR: could not remove the '# centminmod-pq-groups' lines from $conf"
      return 1 ;;
    optout)
      # on EL10 a commented-out copy changes nothing: report the state below
      if [[ "${CENTOS_TEN-}" != 10 ]]; then
        [[ "$NGINX_PQ_GROUPS" != [yY] ]] || echo "NGINX_PQ_GROUPS: the post-quantum line is commented out in $conf, left off"
        return 0
      fi ;;
    user)
      echo "NGINX_PQ_GROUPS: $conf has an edited, moved or commented-and-active '# centminmod-pq-groups' line, left alone: fix it by hand"
      return 0 ;;
  esac
  [[ "$NGINX_PQ_GROUPS" = [yY] ]] || return 0
  if [[ "${CENTOS_TEN-}" = 10 ]]; then
    # EL10: the system crypto policy provides it, so report and never add
    echo "NGINX_PQ_GROUPS: EL10 post-quantum key exchange for HTTPS: $(nginx_pq_groups_el10_status)"
    return 0
  fi
  # none: add the line only when every condition holds
  if [[ -n "$reason" ]]; then
    echo "NGINX_PQ_GROUPS: post-quantum line not added: $reason"
    return 0
  fi
  recs=$(nginx_pq_groups_records)
  case $? in
    1) nginx_pq_groups_warn "$recs" ' (nginx -T failed: scan of /usr/local/nginx/conf, may include files nginx does not load)'
       echo "NGINX_PQ_GROUPS: post-quantum line not added: the current config fails nginx -t"
       return 0 ;;
    2) echo "NGINX_PQ_GROUPS: post-quantum line not added: could not scan the nginx config"
       return 0 ;;
  esac
  nginx_pq_groups_warn "$recs"
  if printf '%s\n' "$recs" | awk -F '\t' -v c="$conf" '$3 == "mark" && $1 != c { found = 1 } END { exit !found }'; then
    echo "NGINX_PQ_GROUPS: a '# centminmod-pq-groups' line outside $conf, left alone: fix it by hand"
    return 0
  fi
  conflict=$(nginx_pq_groups_conflict "$recs")
  if [[ -n "$conflict" ]]; then
    echo "NGINX_PQ_GROUPS: post-quantum line not added: $conflict"
    return 0
  fi
  if [[ "$anchors" != 1 ]]; then
    echo "NGINX_PQ_GROUPS: post-quantum line not added: $conf needs exactly one 'include /usr/local/nginx/conf/ssl_include.conf;' line of its own in http {}"
    return 0
  fi
  if [[ "$NGINX_ALLOWOVERRIDE" != [yY] ]]; then
    echo "NGINX_PQ_GROUPS: post-quantum line not added: NGINX_ALLOWOVERRIDE is not 'y'"
    return 0
  fi
  if ! nginx_pq_groups_validate; then
    echo "NGINX_PQ_GROUPS: post-quantum line not added: this nginx rejects it"
    return 0
  fi
  nginx_pq_groups_edit add && echo "NGINX_PQ_GROUPS: added the post-quantum ssl_ecdh_curve line to $conf"
  return 0
}
# NGINX_PQ_GROUPS helpers: end

mercurial_check() {
  if [[ -f /usr/bin/hg && "$(hg version | head -n1 | grep -o '2.6')" = '2.6' ]]; then
    if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
      yum -y localinstall ${LOCALCENTMINMOD_MIRROR}/centminmodparts/mercurial/centos7/mercurial-4.9-1.x86_64.rpm
    fi
  elif [[ ! -f /usr/bin/hg ]]; then
    if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
      yum -y localinstall ${LOCALCENTMINMOD_MIRROR}/centminmodparts/mercurial/centos7/mercurial-4.9-1.x86_64.rpm
    elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
      yum -y install mercurial
    elif [[ "$CENTOS_NINE" -eq '9' ]]; then
      yum -y install mercurial
    elif [[ "$CENTOS_TEN" -eq '10' ]]; then
      yum -y install mercurial
    fi
  fi
}

run_after_nginx_upgrade() {
  if [[ -d /etc/centminmod && -f /etc/centminmod/run-after-nginx-upgrade.sh ]]; then
    echo
    echo "running /etc/centminmod/run-after-nginx-upgrade.sh"
    bash /etc/centminmod/run-after-nginx-upgrade.sh
    echo
  fi
}

run_after_nginx_install() {
  if [[ -d /etc/centminmod && -f /etc/centminmod/run-after-nginx-install.sh ]]; then
    echo
    echo "running /etc/centminmod/run-after-nginx-install.sh"
    bash /etc/centminmod/run-after-nginx-install.sh
    echo
  fi
}

mold_check() {
    if [[ "$CENTOS_SEVEN" = '7' && "$(uname -m)" = 'x86_64' ]] && [[ "$(rpm -qa centmin-mold | grep -o "centmin-mold-${MOLD_VERSION}")" != "centmin-mold-${MOLD_VERSION}" || ! -s /usr/local/libexec/mold ]]; then
      echo "installing newer mold ${MOLD_VERSION}"
      wget${ipv_forceopt_wget} -q "${LOCALCENTMINMOD_MIRROR}/centminmodparts/mold/centmin-mold-${MOLD_VERSION}-1.el7.x86_64.rpm" -O "${DIR_TMP}/centmin-mold-${MOLD_VERSION}-1.el7.x86_64.rpm"
      echo "yum -y localinstall ${DIR_TMP}/centmin-mold-${MOLD_VERSION}-1.el7.x86_64.rpm"
      yum -y localinstall "${DIR_TMP}/centmin-mold-${MOLD_VERSION}-1.el7.x86_64.rpm"
    elif [[ "$CENTOS_TEN" = '10' && "$(uname -m)" = 'x86_64' ]] && [[ ! -f /usr/bin/mold ]]; then
      yum -y install mold
    elif [[ "$CENTOS_NINE" = '9' && "$(uname -m)" = 'x86_64' ]] && [[ ! -f /usr/bin/mold ]]; then
      yum -y install mold
    elif [[ "$CENTOS_EIGHT" = '8' && "$(uname -m)" = 'x86_64' ]] && [[ ! -f /usr/bin/mold ]]; then
      yum -y install mold
    # elif [[ "$CENTOS_EIGHT" = '8' && "$(uname -m)" = 'x86_64' ]] && [[ "$(rpm -qa centmin-mold | grep -o "centmin-mold-${MOLD_VERSION_EL8}")" != "centmin-mold-${MOLD_VERSION_EL8}" || ! -s /usr/local/libexec/mold ]]; then
    #   echo "installing newer mold ${MOLD_VERSION_EL8}"
    #   wget${ipv_forceopt_wget} -q "${LOCALCENTMINMOD_MIRROR}/centminmodparts/mold/centmin-mold-${MOLD_VERSION_EL8}-1.el8.x86_64.rpm" -O "${DIR_TMP}/centmin-mold-${MOLD_VERSION_EL8}-1.el8.x86_64.rpm"
    #   echo "yum -y localinstall ${DIR_TMP}/centmin-mold-${MOLD_VERSION_EL8}-1.el8.x86_64.rpm"
    #   yum -y localinstall "${DIR_TMP}/centmin-mold-${MOLD_VERSION_EL8}-1.el8.x86_64.rpm"
    fi
}

detect_tlsonethree() {
  if [ "$ngver" ]; then
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      NGINX_DIRINSTALL="$DIR_TMP/freenginx-${ngver}"
    else
      NGINX_DIRINSTALL="$DIR_TMP/nginx-${ngver}"
    fi
  else
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      NGINX_DIRINSTALL="$DIR_TMP/freenginx-${FREENGINX_VERSION}"
    else
      NGINX_DIRINSTALL="$DIR_TMP/nginx-${NGINX_VERSION}"
    fi
  fi
  if [ -f /usr/local/nginx/conf/ssl-include.conf ]; then
    if [[ "$OPENSSL_TLSONETHREE" = [yY] && "$(grep -w 'define NGX_SSL_TLSv1_3' "${NGINX_DIRINSTALL}/src/event/ngx_event_openssl.h")" ]]; then
      # Nginx supports TLS 1.3 ssl_protocols directive
      if [[ "$SSL_PROTOCOL_MODERN" = [yY] ]]; then
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$DISABLE_TLSONEZERO_PROTOCOL" = [yY] ]]; then
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      else
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1 TLSv1.1 TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1 TLSv1.1 TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      fi
    else
      if [[ "$SSL_PROTOCOL_MODERN" = [yY] ]]; then
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.2;|' /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.2;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$DISABLE_TLSONEZERO_PROTOCOL" = [yY] ]]; then
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2;|' /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      else
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1 TLSv1.1 TLSv1.2;|' /usr/local/nginx/conf/ssl-include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1 TLSv1.1 TLSv1.2;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      fi
    fi
  elif [ -f /usr/local/nginx/conf/ssl_include.conf ]; then
    if [[ "$OPENSSL_TLSONETHREE" = [yY] && "$(grep -w 'define NGX_SSL_TLSv1_3' "${NGINX_DIRINSTALL}/src/event/ngx_event_openssl.h")" ]]; then
      # Nginx supports TLS 1.3 ssl_protocols directive
      if [[ "$SSL_PROTOCOL_MODERN" = [yY] ]]; then
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$DISABLE_TLSONEZERO_PROTOCOL" = [yY] ]]; then
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      else
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1 TLSv1.1 TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1 TLSv1.1 TLSv1.2 TLSv1.3;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      fi
    else
      if [[ "$SSL_PROTOCOL_MODERN" = [yY] ]]; then
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.2;|' /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.2;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      elif [[ "$DISABLE_TLSONEZERO_PROTOCOL" = [yY] ]]; then
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2;|' /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1.1 TLSv1.2;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      else
        sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1 TLSv1.1 TLSv1.2;|' /usr/local/nginx/conf/ssl_include.conf
        if [ -f /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf ]; then
          sed -i 's|ssl_protocols .*|ssl_protocols  TLSv1 TLSv1.1 TLSv1.2;|' /usr/local/nginx/conf/conf.d/phpmyadmin_ssl.conf
        fi
      fi
    fi
  fi
}

dynamicmodule_file() {
  if [ "$ngver" ]; then
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      NGINX_DIRINSTALL="$DIR_TMP/freenginx-${ngver}"
    else
      NGINX_DIRINSTALL="$DIR_TMP/nginx-${ngver}"
    fi
  else
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      NGINX_DIRINSTALL="$DIR_TMP/freenginx-${FREENGINX_VERSION}"
    else
      NGINX_DIRINSTALL="$DIR_TMP/nginx-${NGINX_VERSION}"
    fi
  fi
  NGX_DYNAMICCHECK=$(grep 'DYNAMIC_MODULES=' "$NGINX_DIRINSTALL/auto/options")
  if [ "$NGX_DYNAMICCHECK" ]; then
    echo
    echo "nginx dynamic module support detected"
    echo
    DYNAMIC_SUPPORT=y
    # force disable nginx modsecurity module as it conflicts with nginx
    # 1.9.11+ dynamic module builds
    # NGINX_MODSECURITY='n'
    # create include file to load nginx dynamic modules in main context in nginx.conf
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      rm -rf /usr/local/nginx/conf/dynamic-modules.conf
    fi
    touch /usr/local/nginx/conf/dynamic-modules.conf
    if [ ! -f /usr/local/nginx/conf/dynamic-modules-includes.conf ]; then
      touch /usr/local/nginx/conf/dynamic-modules-includes.conf
    fi
    if [[ ! "$(grep -w 'dynamic-modules-includes.conf' /usr/local/nginx/conf/dynamic-modules.conf)" ]]; then
      echo "# place custom load_module lines in this dynamic-modules-includes.conf" >> /usr/local/nginx/conf/dynamic-modules.conf
      echo "# file so that they persistent i.e. for manually dropped in dynamic modules" >> /usr/local/nginx/conf/dynamic-modules.conf
      echo "include /usr/local/nginx/conf/dynamic-modules-includes.conf;" >> /usr/local/nginx/conf/dynamic-modules.conf
    fi
    # setup include file /usr/local/nginx/conf/dynamic-modules.conf in nginx.conf
    # (skipped on fresh installs until nginx.conf is copied)
    if [[ -f /usr/local/nginx/conf/nginx.conf && ! "$(grep 'dynamic-modules.conf' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|^pcre_jit on;|pcre_jit on;\ninclude \/usr\/local\/nginx\/conf\/dynamic-modules.conf;\n|g' /usr/local/nginx/conf/nginx.conf
      sed -i 's|^pcre_jit off;|pcre_jit on;\ninclude \/usr\/local\/nginx\/conf\/dynamic-modules.conf;\n|g' /usr/local/nginx/conf/nginx.conf
    fi
    if [[ -f /usr/local/nginx/conf/nginx.conf && "$(grep 'dynamic-modules.conf' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|^#include \/usr\/local\/nginx\/conf\/dynamic-modules.conf;|include \/usr\/local\/nginx\/conf\/dynamic-modules.conf;|g' /usr/local/nginx/conf/nginx.conf
    fi
    # custom dynamic loading module flag include sourced file
    if [ -f "${CONFIGSCANBASE}/custom_nginxmodules.inc" ]; then
        # default is at /etc/centminmod/custom_nginxmodules.inc
        source "${CONFIGSCANBASE}/custom_nginxmodules.inc"
    fi
  else
    # comment out include file /usr/local/nginx/conf/dynamic-modules.conf in nginx.conf
    # in it exists and you're moving to an nginx version that doesn't support dynamic module
    # loading
    if [[ -f /usr/local/nginx/conf/dynamic-modules.conf && -f /usr/local/nginx/conf/nginx.conf ]]; then
      if [[ "$(grep 'dynamic-modules.conf' /usr/local/nginx/conf/nginx.conf)" ]]; then
        sed -i 's|^include \/usr\/local\/nginx\/conf\/dynamic-modules.conf;|#include \/usr\/local\/nginx\/conf\/dynamic-modules.conf;|g' /usr/local/nginx/conf/nginx.conf
      fi
    fi
  fi # NGX_DYNAMICCHECK check
}

ngx_dynamicfunction() {
  # inc/nginx_install.inc referenced ngx_dynamicfunction function
  if [ "$1" ]; then
    NGINX_VERSION=$NGINX_VERSION
    echo "ngx_dynamicfunction NGINX_VERSION=$NGINX_VERSION"
  fi
  if [[ "$2" = 'y' ]]; then
    NGINX_HTTP2=$NGINX_HTTP2
    echo "ngx_dynamicfunction NGINX_HTTP2=$NGINX_HTTP2"
  fi
  if [ ! -d /usr/local/nginx/conf ]; then
    mkdir -p /usr/local/nginx/conf
  fi
  if [ -d /usr/local/nginx/conf ]; then
    # detection routine to see if Nginx supports Dynamic modules from nginx 1.9.11+
    if command -v figlet >/dev/null 2>&1; then
        figlet -ckf standard "Check Nginx Dynamic Module Support"
    fi
    echo
    echo "NGX_DYNAMICCHECK nginx_configure"
    pwd
    dynamicmodule_file
  if [[ "$ngver" = 'angie' ]]; then
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-angie/src/core/nginx.h")
  elif [ "$ngver" ]; then
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/freenginx-$ngver/src/core/nginx.h")
    else
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-$ngver/src/core/nginx.h")
    fi
    echo "DETECT_NGXVER=$DETECT_NGXVER"
  else
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/freenginx-${NGINX_VERSION}/src/core/nginx.h")
    else
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-${NGINX_VERSION}/src/core/nginx.h")
    fi
    echo "DETECT_NGXVER=$DETECT_NGXVER"
  fi
  if [[ "$DETECT_NGXVER" -ge '1011005' && "$DYNAMIC_SUPPORT" = [yY] ]]; then
    WITHCOMPAT_OPT=' --with-compat'
  else
    WITHCOMPAT_OPT=""
  fi
  fi # check for /usr/local/nginx/conf
}

luaworkaroundfix() {
  #################################################################################
  # work around for lua-nginx-module 0.10 branch which adds new futures supported by
  # openssl but not by libressl which nginx compiles against so this routine checks
  # if lua-nginx-module 0.10 branch is loaded and switches back to openssl if detected
  # https://community.centminmod.com/posts/24549/
  CHECK_LUAVERSIONEND=$(echo "$ORESTY_LUANGINXVER"  | cut -d . -f3)
  CHECK_LUAVERSIONMID=$(echo "$ORESTY_LUANGINXVER"  | cut -d . -f2)
  CHECK_LUAVERSIONSTART=$(echo "$ORESTY_LUANGINXVER"  | cut -d . -f1)
  if [[ "$CHECK_LUAVERSIONEND" != '0' && "$CHECK_LUAVERSIONMID" -ge '10' && "$CHECK_LUAVERSIONSTART" -ge '0' ]]; then
    LIBRESSL_SWITCH='n'
  elif [[ "$CHECK_LUAVERSIONEND" -eq '0' && "$CHECK_LUAVERSIONMID" -ge '10' && "$CHECK_LUAVERSIONSTART" -ge '0' ]]; then
    LIBRESSL_SWITCH='n'
    luaopensslpatch
  fi
}

libresslcompile_fix() {
  if [[ "$(grep install_sw auto/lib/openssl/make >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
    if [[ "$LIBRESSL_SWITCH" = [yY] ]]; then
      if [ -f auto/lib/openssl/make ]; then
        sed -i 's|install_sw LIBDIR=lib|install LIBDIR=lib|' auto/lib/openssl/make
      fi
    fi
  fi
}

# nginx-dav-ext-module 3.x links libxml2 + libxslt, older 0.x releases link expat
nginx_webdav_deps() {
  local pkgs='libxml2-devel libxslt-devel' hdr
  local hdrs=(/usr/include/libxml2/libxml/parser.h /usr/include/libxslt/xslt.h)
  if [[ "${NGINX_EXTWEBDAVVER%%.*}" -lt 3 ]]; then
    pkgs='expat-devel'
    hdrs=(/usr/include/expat.h)
  fi
  for hdr in "${hdrs[@]}"; do
    if [[ ! -f "$hdr" ]]; then
      echo "installing $pkgs for nginx-dav-ext-module ${NGINX_EXTWEBDAVVER}"
      yum${CACHESKIP} -q -y install $pkgs || { echo "ERROR: could not install $pkgs for nginx-dav-ext-module" >&2; return 1; }
      return 0
    fi
  done
  echo "$pkgs found"
}

nginx_sticky_api_fix() {
  # nginx-sticky-module-ng (bitbucket master, last commit 2016) no longer
  # compiles on current nginx, Angie or freenginx. Patch its source; idempotent:
  # - nginx 1.23.0 replaced ngx_http_parse_multi_header_lines(&r->headers_in.cookies, ...)
  #   with (r, r->headers_in.cookie, ...) returning ngx_table_elt_t *
  # - Angie's round robin peer has no 'accessed' field: where nginx sets
  #   accessed = now on a failure, Angie sets recover_at = now + fail_timeout
  local sticky_src="${DIR_TMP}/${NGX_STICKYDIR}/ngx_http_sticky_module.c"
  [[ -f "$sticky_src" ]] || return 0
  if ! grep -q 'r->headers_in.cookie, ' "$sticky_src" && grep -q 'ngx_http_parse_multi_header_lines(&r->headers_in.cookies, ' "$sticky_src"; then
    sed -i 's|^\tif (ngx_http_parse_multi_header_lines(&r->headers_in.cookies, &iphp->sticky_conf->cookie_name, &route) != NGX_DECLINED) {$|#if (nginx_version >= 1023000)\n\tif (ngx_http_parse_multi_header_lines(r, r->headers_in.cookie, \&iphp->sticky_conf->cookie_name, \&route) != NULL) {\n#else\n&\n#endif|' "$sticky_src"
    cecho "nginx-sticky-module-ng: cookie lookup switched to the nginx 1.23.0+ API" $boldyellow
  fi
  if ! grep -q 'ngx_sticky_peer_recovered' "$sticky_src" && grep -q 'now - peer->accessed > peer->fail_timeout' "$sticky_src"; then
    sed -i -e 's|now - peer->accessed > peer->fail_timeout|ngx_sticky_peer_recovered(now, peer)|' \
      -e '/^#include "ngx_http_sticky_misc.h"$/a #if defined(angie_version)\n#define ngx_sticky_peer_recovered(now, peer)  ((now) > (peer)->recover_at)\n#else\n#define ngx_sticky_peer_recovered(now, peer)  ((now) - (peer)->accessed > (peer)->fail_timeout)\n#endif' "$sticky_src"
    cecho "nginx-sticky-module-ng: fail_timeout check made Angie compatible (recover_at)" $boldyellow
  fi
}

nginx_sticky_native_switch() {
  # nginx 1.29.6+ and Angie build a native ngx_http_upstream_sticky_module that
  # registers the same 'sticky' directive as nginx-sticky-module-ng and is matched
  # first, so NGINX_STICKY='y' disables it. freenginx has no native sticky module
  # and its configure rejects both switches. Angie is checked by name because
  # Angie 1.11.x reports a nginx_version below 1029006
  if [[ "$ngver" = 'angie' ]]; then
    NGX_STICKY_NATIVEOPT=' --without-http_upstream_sticky_module'
  elif [[ "$FREENGINX_INSTALL" = [yY] ]]; then
    NGX_STICKY_NATIVEOPT=""
  elif [[ "$DETECT_NGXVER" -ge '1031000' ]]; then
    NGX_STICKY_NATIVEOPT=' --without-http_upstream_sticky_module'
  elif [[ "$DETECT_NGXVER" -ge '1029006' ]]; then
    # nginx 1.29.6-1.30.x only have the older switch name
    NGX_STICKY_NATIVEOPT=' --without-http_upstream_sticky'
  else
    NGX_STICKY_NATIVEOPT=""
  fi
  echo
  cecho "WARNING: NGINX_STICKY='y' third-party nginx-sticky-module-ng is deprecated and unmaintained" $boldyellow
  if [ -n "$NGX_STICKY_NATIVEOPT" ]; then
    cecho "WARNING: native sticky module disabled with${NGX_STICKY_NATIVEOPT} so the third-party 'sticky' directive works" $boldyellow
    cecho "WARNING: move upstreams to the native 'sticky cookie' directive and set NGINX_STICKY='n'" $boldyellow
  else
    cecho "WARNING: native 'sticky cookie' needs nginx 1.29.6+ or Angie, plan to move upstreams to it and set NGINX_STICKY='n'" $boldyellow
  fi
  echo
}

njs_quickjs_build() {
  # NGINX_NJS_QUICKJS='y': build a position independent static libquickjs.a
  # (bellard QuickJS, as nginx.org's njs packages do) and pass its directory to
  # nginx --with-cc-opt -I and --with-ld-opt -L. njs nginx/config then detects
  # QuickJS and builds the qjs engine next to the default njs engine, so
  # 'js_engine qjs;' works. Only quickjs.h and libquickjs.a are copied to
  # ${DIR_TMP}/njs-quickjs, keeping QuickJS's other headers (list.h, cutils.h)
  # off the include path of every nginx module. Runs after the compiler is
  # chosen so QuickJS is built with the same CC as nginx
  NJS_QUICKJS_INC_OPT=""
  NJS_QUICKJS_LD_OPT=""
  if [[ "$NGINX_NJS" != [yY] || "$NGINX_NJS_QUICKJS" != [yY] ]]; then
    return 0
  fi
  local qjs_out="${DIR_TMP}/njs-quickjs" qjs_cc
  # nginx's compiler without any -flto in CC (clang LTO builds), so
  # libquickjs.a holds plain objects that every njs link step can use
  qjs_cc=$(echo "${CC:-gcc}" | sed -e 's/ -flto[^ ]*//g')
  echo
  cecho "Build QuickJS ${NGINX_NJS_QUICKJS_VER} for njs 'js_engine qjs;' (NGINX_NJS_QUICKJS='y')" $boldyellow
  rm -rf "$qjs_out"
  pushd "$DIR_TMP" >/dev/null || return 1
  if ! nginxquickjstarball; then
    popd >/dev/null
    cecho "Error: QuickJS ${NGINX_NJS_QUICKJS_VER} download failed" $boldyellow
    return 1
  fi
  popd >/dev/null
  # CFLAGS from the environment: the QuickJS Makefile appends its own defines
  # and -fwrapv with CFLAGS+=, which a make command line CFLAGS would override.
  # Only the libquickjs.a target, so no libquickjs.lto.a that njs tries first
  if ! (cd "${DIR_TMP}/${NGX_QUICKJSDIR}" && CFLAGS='-fPIC' make${MAKETHREADS} CC="$qjs_cc" libquickjs.a) || [ ! -f "${DIR_TMP}/${NGX_QUICKJSDIR}/libquickjs.a" ]; then
    cecho "Error: QuickJS ${NGINX_NJS_QUICKJS_VER} libquickjs.a build failed" $boldyellow
    return 1
  fi
  mkdir -p "$qjs_out"
  \cp -f "${DIR_TMP}/${NGX_QUICKJSDIR}/quickjs.h" "${DIR_TMP}/${NGX_QUICKJSDIR}/libquickjs.a" "$qjs_out/" || return 1
  NJS_QUICKJS_INC_OPT="-I${qjs_out} "
  NJS_QUICKJS_LD_OPT="-L${qjs_out} "
  cecho "QuickJS ${NGINX_NJS_QUICKJS_VER} libquickjs.a ready in ${qjs_out}" $boldgreen
  echo
  return 0
}

angie_acme_switch() {
  # NGINX_ANGIE_ACME='y' (default): Angie builds get Angie's built-in ACME client
  # module (static only, no extra libraries). It does nothing until a vhost uses
  # acme_client, and its DNS-01 responder only listens on UDP port 53 for an
  # acme_client with challenge=dns and no acme_hook. nginx and freenginx have no
  # such switch. Angie's own version comes from angie.h, because nginx_version
  # in Angie's nginx.h is the nginx base version
  ANGIE_ACMEOPT=""
  if [[ "$NGINX_ANGIE_ACME" = [yY] && "$ngver" = 'angie' ]]; then
    local angie_ver
    angie_ver=$(awk '/define angie_version / {print $3}' "/svr-setup/nginx-angie/src/core/angie.h" 2>/dev/null)
    if [[ "$angie_ver" =~ ^[0-9]+$ && "$angie_ver" -ge '1005000' ]]; then
      ANGIE_ACMEOPT=' --with-http_acme_module'
    else
      cecho "NGINX_ANGIE_ACME='y' skipped: Angie's ACME module needs Angie 1.5.0+ (angie_version ${angie_ver:-unknown})" $boldyellow
    fi
  fi
}

luaresty_extras_install() {
  # optional pure Lua libraries for ORESTY_LUANGINX='y', each behind its own
  # ORESTY_LUA* toggle (default 'n'). Files only: installed into
  # /usr/local/nginx-dep/lib/lua/5.1 next to the bundled lua-resty-* libraries,
  # which lua-package-path-include.conf already covers, so there is no nginx
  # module or ./configure change. A failed download or install skips that
  # library with a warning and leaves a copy from an earlier build in place
  local lualibdir="/usr/local/nginx-dep/lib/lua/${BUILDLUA_VER}"
  if [[ "$ORESTY_LUALIMITTRAFFIC" = [yY] ]]; then
    # resty.limit.req/conn/count/traffic: limits kept in lua_shared_dict, so per server only
    if nginx_extra_tarball "$NGX_LUALIMITTRAFFICLINKFILE" "$NGX_LUALIMITTRAFFICLINK" "$NGX_LUALIMITTRAFFIC_SHA256" && (cd "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}" && LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'); then
      cecho "lua-resty-limit-traffic ${ORESTY_LUALIMITTRAFFICVER} installed" $boldgreen
    else
      cecho "WARNING: ORESTY_LUALIMITTRAFFIC='y' lua-resty-limit-traffic ${ORESTY_LUALIMITTRAFFICVER} not installed (download or install failed)" $boldyellow
    fi
  fi
  if [[ "$ORESTY_LUAHTTP" = [yY] ]]; then
    # resty.http cosocket HTTP client: rewrite, access, content and timer phases,
    # not header_filter, body_filter or log. mTLS client certs need ORESTY_LUAOPENSSL='y'
    if nginx_extra_tarball "$NGX_LUAHTTPLINKFILE" "$NGX_LUAHTTPLINK" "$NGX_LUAHTTP_SHA256" && (cd "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}" && LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'); then
      cecho "lua-resty-http ${ORESTY_LUAHTTPVER} installed" $boldgreen
    else
      cecho "WARNING: ORESTY_LUAHTTP='y' lua-resty-http ${ORESTY_LUAHTTPVER} not installed (download or install failed)" $boldyellow
    fi
  fi
  if [[ "$ORESTY_LUAOPENSSL" = [yY] ]]; then
    # resty.openssl LuaJIT FFI bindings resolve libcrypto/libssl symbols through
    # nginx (system OpenSSL, or a static one exported by NGINX_COMPILE_EXPORT='y')
    if [[ "$AWS_LC_SWITCH" = [yY] || "$BORINGSSL_SWITCH" = [yY] ]]; then
      cecho "WARNING: lua-resty-openssl supports OpenSSL 1.1.1, 3.x and 4.x only, not the AWS-LC or BoringSSL this nginx links" $boldyellow
    fi
    if nginx_extra_tarball "$NGX_LUAOPENSSLLINKFILE" "$NGX_LUAOPENSSLLINK" "$NGX_LUAOPENSSL_SHA256" && (cd "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}" && LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'); then
      cecho "lua-resty-openssl ${ORESTY_LUAOPENSSLVER} installed" $boldgreen
    else
      cecho "WARNING: ORESTY_LUAOPENSSL='y' lua-resty-openssl ${ORESTY_LUAOPENSSLVER} not installed (download or install failed)" $boldyellow
    fi
  fi
  if [[ "$ORESTY_LUAPROMETHEUS" = [yY] ]]; then
    # require "prometheus": needs lua_shared_dict prometheus_metrics and
    # init_worker_by_lua* setup, metrics updated in log_by_lua* and served by
    # content_by_lua*. No Makefile, the three module files are copied
    if nginx_extra_tarball "$NGX_LUAPROMETHEUSLINKFILE" "$NGX_LUAPROMETHEUSLINK" "$NGX_LUAPROMETHEUS_SHA256" && \cp -pf "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}/prometheus.lua" "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}/prometheus_keys.lua" "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}/prometheus_resty_counter.lua" "${lualibdir}/"; then
      cecho "nginx-lua-prometheus ${ORESTY_LUAPROMETHEUSVER} installed" $boldgreen
    else
      cecho "WARNING: ORESTY_LUAPROMETHEUS='y' nginx-lua-prometheus ${ORESTY_LUAPROMETHEUSVER} not installed (download or install failed)" $boldyellow
    fi
  fi
  if [[ "$ORESTY_LUAJA4" = [yY] ]]; then
    # lua-resty-ja4 needs lua-resty-core 0.1.32+ for ngx.ssl.clienthello
    # get_client_hello_ciphers() and get_client_hello_ext_present()
    if [[ "$(printf '%s\n' "$ORESTY_LUARESTYCOREVER" '0.1.32' | sort -V | head -n1)" != '0.1.32' ]]; then
      cecho "WARNING: ORESTY_LUAJA4='y' skipped: lua-resty-ja4 needs lua-resty-core 0.1.32+, ORESTY_LUARESTYCOREVER='${ORESTY_LUARESTYCOREVER}'" $boldyellow
    else
      # phase hooks, in a server {} with ssl:
      #   ssl_client_hello_by_lua_block { require("resty.ja4").compute() }
      #     JA4 from the TLS ClientHello, kept in ngx.ctx for the connection
      #   access_by_lua*, header_filter_by_lua* or log_by_lua*:
      #     require("resty.ja4").get() reads it back,
      #     require("resty.ja4h").compute() builds JA4H from the request headers
      # ssl_client_hello_by_lua* needs OpenSSL 1.1.1+ (system OpenSSL on EL8/9/10),
      # AWS-LC and BoringSSL builds reject it while JA4H still works. No install
      # target (its Makefile only runs docker tests), the module files are copied
      if [[ "$AWS_LC_SWITCH" = [yY] || "$BORINGSSL_SWITCH" = [yY] ]]; then
        cecho "WARNING: lua-resty-ja4 TLS JA4 needs ssl_client_hello_by_lua*, which AWS-LC and BoringSSL builds reject, only JA4H works" $boldyellow
      fi
      if nginx_extra_tarball "$NGX_LUAJA4LINKFILE" "$NGX_LUAJA4LINK" "$NGX_LUAJA4_SHA256" && mkdir -p "${lualibdir}/resty/ja4" && \cp -pf "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}/lib/resty/ja4.lua" "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}/lib/resty/ja4h.lua" "${lualibdir}/resty/" && \cp -pf "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}/lib/resty/ja4/"*.lua "${lualibdir}/resty/ja4/"; then
        cecho "lua-resty-ja4 ${ORESTY_LUAJA4VER} installed" $boldgreen
      else
        cecho "WARNING: ORESTY_LUAJA4='y' lua-resty-ja4 ${ORESTY_LUAJA4VER} not installed (download or install failed)" $boldyellow
      fi
    fi
  fi
}

# build dependencies of the optional nginx modules below: installs <packages>
# when one of <files> is missing, returns 1 if that fails or a file is still missing
# nginx_module_deps <label> <packages> <extra yum options> <files>...
nginx_module_deps() {
  local label="$1" pkgs="$2" yumopt="$3" f
  shift 3
  for f in "$@"; do
    if [[ ! -e "$f" ]]; then
      echo "installing $pkgs for $label"
      yum${CACHESKIP} -q -y install $pkgs $yumopt || { echo "ERROR: could not install $pkgs for $label" >&2; return 1; }
      break
    fi
  done
  for f in "$@"; do
    [[ -e "$f" ]] || { echo "ERROR: $f not found after installing $pkgs for $label" >&2; return 1; }
  done
  echo "$pkgs found"
}

# nginx_extra_module_so add|remove <module.so>...
# add: load the dynamic module via dynamic-modules.conf; remove: delete a module
# left by an earlier build, including its .so.old copy, unless
# NGXDYNAMIC_MANUALOVERRIDE='y'. As with other dynamic modules, a rebuild with
# the module still on leaves make install's .so.old
nginx_extra_module_so() {
  local action="$1" so
  shift
  for so in "$@"; do
    if [[ "$action" = 'add' ]]; then
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/${so}\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      rm -f "/usr/local/nginx/modules/${so}.old"
    elif [[ "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
      rm -f "/usr/local/nginx/modules/${so}" "/usr/local/nginx/modules/${so}.old"
    fi
  done
}

nginx_extra_modules() {
  # optional third-party modules, each default 'n':
  #   NGINX_AUTHJWT    kjdev/nginx-auth-jwt: auth_jwt JWT/JWKS validation
  #   NGINX_KEYVAL     kjdev/nginx-keyval: keyval/keyval_zone, NGINX_KEYVAL_REDIS='y'
  #                    adds keyval_zone_redis (hiredis)
  #   NGINX_RATELIMIT  weserv/rate-limit-nginx-module: rate_limit, GCRA kept in
  #                    Redis/Valkey through an nginx upstream
  #   NGINX_OTEL       nginx/nginx-otel: otel_trace OTLP/gRPC traces, dynamic only
  # Sets AUTHJWTOPT, KEYVALOPT, RATELIMITOPT and OTELOPT. A failed download or
  # build dependency install returns 1, so the build stops before ./configure.
  # NGINX_OTEL instead skips with a warning when its dependencies cannot be met
  AUTHJWTOPT=""
  KEYVALOPT=""
  RATELIMITOPT=""
  OTELOPT=""
  # read by nginx-keyval's config during ./configure
  unset NGX_KEYVAL_ZONE_REDIS NGX_HTTP_KEYVAL_ZONE_REDIS

  if [[ "$NGINX_AUTHJWT" = [yY] ]]; then
    local ngx_static_tls=n
    # QUIC builds link the shared /opt/openssl-quic, their OPENSSLOPT is only
    # cleared after this point
    if [[ "$LIBRESSLOPT" = *--with-openssl=* ]]; then
      ngx_static_tls=y
    elif [[ "$OPENSSLOPT" = *--with-openssl=* && "$ngver" != 'quic' ]] && [[ "$NGINX_QUIC_SUPPORT" != [yY] || "$DETECT_NGXVER" -lt '1025000' ]]; then
      ngx_static_tls=y
    fi
    if [[ "$ngx_static_tls" = [yY] ]]; then
      # its -lssl -lcrypto would resolve to the system OpenSSL ahead of the
      # static source built OpenSSL/LibreSSL that nginx compiles in
      cecho "WARNING: NGINX_AUTHJWT='y' skipped: nginx-auth-jwt links -lssl -lcrypto, which needs nginx linked to a shared TLS library (system OpenSSL, AWS-LC, BoringSSL or quicTLS), not a static source built OpenSSL or LibreSSL" $boldyellow
    else
      if [[ "$AWS_LC_SWITCH" = [yY] || "$BORINGSSL_SWITCH" = [yY] ]]; then
        cecho "WARNING: nginx-auth-jwt is tested upstream with OpenSSL 1.1.1 and 3.x only, not AWS-LC or BoringSSL" $boldyellow
      fi
      nginx_module_deps 'nginx-auth-jwt' 'jansson-devel' '' /usr/include/jansson.h || return 1
      # the release '-full' asset carries the nxe-json, nxe-jwx and nxe-phase
      # git submodules that a tag archive lacks
      if ! nginx_extra_tarball "$NGX_AUTHJWTLINKFILE" "$NGX_AUTHJWTLINK" "$NGX_AUTHJWT_SHA256"; then
        cecho "Error: NGINX_AUTHJWT='y' nginx-auth-jwt ${NGINX_AUTHJWTVER} download failed" $boldyellow
        return 1
      fi
      if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_AUTHJWT" = [yY] ]]; then
        AUTHJWTOPT=" --add-dynamic-module=../${NGX_EXTRA_TARBALLDIR}"
        nginx_extra_module_so add ngx_http_auth_jwt_module.so
      else
        AUTHJWTOPT=" --add-module=../${NGX_EXTRA_TARBALLDIR}"
      fi
    fi
  fi
  [[ "$AUTHJWTOPT" = *--add-dynamic-module* ]] || nginx_extra_module_so remove ngx_http_auth_jwt_module.so

  if [[ "$NGINX_KEYVAL" = [yY] ]]; then
    if [[ "$NGINX_KEYVAL_REDIS" = [yY] ]]; then
      # hiredis-devel is in EPEL only
      nginx_module_deps 'nginx-keyval keyval_zone_redis' 'hiredis-devel' '--enablerepo=epel' /usr/include/hiredis/hiredis.h || return 1
      # nginx-keyval's config then defines NGX_HAVE_KEYVAL_ZONE_REDIS and links -lhiredis
      export NGX_KEYVAL_ZONE_REDIS=1
      cecho "NGINX_KEYVAL_REDIS='y': keyval_zone_redis connects to Redis and runs blocking commands in the nginx worker for each lookup, keep Redis on localhost" $boldyellow
      cecho "NGINX_KEYVAL_REDIS='y': command_timeout does not stop a Redis that accepts the connection but never answers while nginx.conf sets timer_resolution (Centmin Mod default), the worker then waits until Redis closes the connection" $boldyellow
    fi
    if ! nginx_extra_tarball "$NGX_KEYVALLINKFILE" "$NGX_KEYVALLINK" "$NGX_KEYVAL_SHA256"; then
      cecho "Error: NGINX_KEYVAL='y' nginx-keyval ${NGINX_KEYVALVER} download failed" $boldyellow
      return 1
    fi
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_KEYVAL" = [yY] ]]; then
      KEYVALOPT=" --add-dynamic-module=../${NGX_EXTRA_TARBALLDIR}"
      nginx_extra_module_so add ngx_http_keyval_module.so
      # nginx-keyval also builds ngx_stream_keyval_module when stream is built
      if [ -n "$STREAM" ]; then
        nginx_extra_module_so add ngx_stream_keyval_module.so
      fi
    else
      KEYVALOPT=" --add-module=../${NGX_EXTRA_TARBALLDIR}"
    fi
  fi
  if [[ "$KEYVALOPT" != *--add-dynamic-module* ]]; then
    nginx_extra_module_so remove ngx_http_keyval_module.so ngx_stream_keyval_module.so
  elif [ -z "$STREAM" ]; then
    nginx_extra_module_so remove ngx_stream_keyval_module.so
  fi

  if [[ "$NGINX_RATELIMIT" = [yY] ]]; then
    if ! nginx_extra_tarball "$NGX_RATELIMITLINKFILE" "$NGX_RATELIMITLINK" "$NGX_RATELIMIT_SHA256"; then
      cecho "Error: NGINX_RATELIMIT='y' rate-limit-nginx-module ${NGINX_RATELIMITCOMMIT} download failed" $boldyellow
      return 1
    fi
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_RATELIMIT" = [yY] ]]; then
      RATELIMITOPT=" --add-dynamic-module=../${NGX_EXTRA_TARBALLDIR}"
      nginx_extra_module_so add ngx_http_rate_limit_module.so
    else
      RATELIMITOPT=" --add-module=../${NGX_EXTRA_TARBALLDIR}"
    fi
    echo
    cecho "NGINX_RATELIMIT='y': rate_limit only works with the redis-rate-limiter module loaded into Redis or Valkey" $boldyellow
    cecho "  (https://github.com/onsigntv/redis-rate-limiter, 'loadmodule /path/to/ratelimit.so'), reached via rate_limit_pass <upstream>" $boldyellow
    cecho "  simpler alternative without a Redis module: an INCR/EXPIRE counter with lua-resty-redis (ORESTY_LUANGINX='y')" $boldyellow
    echo
  fi
  [[ "$RATELIMITOPT" = *--add-dynamic-module* ]] || nginx_extra_module_so remove ngx_http_rate_limit_module.so

  if [[ "$NGINX_OTEL" = [yY] ]]; then
    local otel_skip="" otel_cmakever
    if [[ "$DYNAMIC_SUPPORT" != [yY] ]]; then
      otel_skip='ngx_otel_module is a dynamic module only and nginx dynamic module support was not detected'
    elif [[ "$OPENSSL_SYSTEM_USE" != [yY] || "$OPENSSLOPT" = *--with-openssl=* ]]; then
      # gRPC_SSL_PROVIDER=package: the module's gRPC links the system OpenSSL,
      # a second TLS library next to the one nginx links
      otel_skip='its gRPC links the system OpenSSL, so nginx must use the system OpenSSL too (not AWS-LC, BoringSSL, LibreSSL, quicTLS or a source built OpenSSL)'
    elif ! nginx_module_deps 'nginx-otel' 'cmake git gcc-c++ c-ares-devel openssl-devel zlib-devel' '' /usr/bin/cmake /usr/bin/git /usr/bin/g++ /usr/include/ares.h /usr/include/openssl/ssl.h /usr/include/zlib.h; then
      otel_skip='its build dependencies could not be installed'
    else
      otel_cmakever=$(cmake --version 2>/dev/null | awk 'NR==1 {print $3}')
      if [[ "$(printf '%s\n' '3.16.3' "$otel_cmakever" | sort -V | head -n1)" != '3.16.3' ]]; then
        otel_skip="it needs cmake 3.16.3+, found '${otel_cmakever}'"
      fi
    fi
    if [ -n "$otel_skip" ]; then
      cecho "WARNING: NGINX_OTEL='y' skipped: $otel_skip" $boldyellow
    else
      if ! nginx_extra_tarball "$NGX_OTELLINKFILE" "$NGX_OTELLINK" "$NGX_OTEL_SHA256"; then
        cecho "Error: NGINX_OTEL='y' nginx-otel ${NGINX_OTELVER} download failed" $boldyellow
        return 1
      fi
      # its config runs cmake during nginx ./configure against this nginx tree
      OTELOPT=" --add-dynamic-module=../${NGX_EXTRA_TARBALLDIR}"
      nginx_extra_module_so add ngx_otel_module.so
      echo
      cecho "NGINX_OTEL='y': nginx ./configure runs cmake, which git clones gRPC (with protobuf, abseil and re2) and opentelemetry-cpp from github.com" $boldyellow
      cecho "  and fetches gRPC third-party archives from storage.googleapis.com, the module is ~90MB with debug info" $boldyellow
      cecho "  and nginx make then compiles them, a long C++ build. A clone or compile failure stops the nginx build" $boldyellow
      echo
    fi
  fi
  [[ -n "$OTELOPT" ]] || nginx_extra_module_so remove ngx_otel_module.so
  return 0
}

# true for nginx 1.9+ (stream, threads and reuseport) and the named mainline builds;
# a numeric test, so a new release such as 1.32 needs no version list update
ngx_version_modern() {
  case "$1" in
    master|master-google|quic) return 0 ;;
  esac
  [[ "$1" =~ ^([0-9]+)\.([0-9]+)$ ]] || return 1
  (( 10#${BASH_REMATCH[1]} > 1 || ( 10#${BASH_REMATCH[1]} == 1 && 10#${BASH_REMATCH[2]} >= 9 ) ))
}

# SO_REUSEPORT on the running kernel: 0 = accepted, 3 = rejected, anything else = not
# tested (no perl or Socket module). nginx built with reuseport fails to start when
# setsockopt(SO_REUSEPORT) fails, and nginx -t does not catch it (old OpenVZ or
# container kernels); 15 is SO_REUSEPORT on x86_64 Linux
ngx_kernel_reuseport() {
  perl -MSocket -e 'my $o = eval { Socket::SO_REUSEPORT() } || 15; socket(my $s, PF_INET, SOCK_STREAM, 0) or exit 1; setsockopt($s, SOL_SOCKET, $o, 1) or exit 3' >/dev/null 2>&1
}

funct_nginxconfigure() {

if [ -f "${CM_INSTALLDIR}/inc/custom_config.inc" ]; then
    source "${CM_INSTALLDIR}/inc/custom_config.inc"
fi

if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
    # default is at /etc/centminmod/custom_config.inc
    dos2unix -q "${CONFIGSCANBASE}/custom_config.inc"
    source "${CONFIGSCANBASE}/custom_config.inc"
fi

if [ -f "${CM_INSTALLDIR}/inc/z_custom.inc" ]; then
    dos2unix -q "${CM_INSTALLDIR}/inc/z_custom.inc"
    source "${CM_INSTALLDIR}/inc/z_custom.inc"
fi

if [[ ! "$(rpm -qa gd | grep -o gd)" || ! "$(rpm -qa gd-devel | grep -o gd-devel)" ]]; then
  yum -y install gd gd-devel
fi

if [[ "$LIBRESSL_SWITCH" = [yY] ]]; then
  # don't use system OpenSSL for Nginx
  OPENSSL_SYSTEM_USE='n'
  ORESTY_LUASTREAM='n'
  ORESTY_LUANGINX='n'
elif [[ "$BORINGSSL_SWITCH" = [yY] ]]; then
  # don't use system OpenSSL for Nginx
  OPENSSL_SYSTEM_USE='n'
elif [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
  OPENSSL_SYSTEM_USE='n'
fi

if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
  # give AWS-LC priority over quicTLS for HTTP/3 QUIC
  if [[ "$AWS_LC_SWITCH" = [yY] ]]; then
    # Lua modules build with AWS-LC via luanginx_module_fixes, which applies
    # the unmerged upstream AWS-LC compatibility patches
    OPENSSL_SYSTEM_USE='n'
    NGINX_QUIC_SUPPORT='n'
  elif [[ "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
    OPENSSL_SYSTEM_USE='n'
    AWS_LC_SWITCH='n'
  fi
fi

# compiling Nginx with LTO support takes 2-4x times the memory
# and cpu resources to do and takes 2-4x times longer to compile
# so only do it for servers with enough cpu cores and memory
if [[ "$NGINX_LTO_FORCE" = [yY] && "$BORINGSSL_SWITCH" != [yY] ]] || [[ "$CPUS_LTO" -ge '16' && "$TOTALMEMMB" -ge '31000' && "$BORINGSSL_SWITCH" != [yY] ]]; then
  NGINX_FATLTO_OBJECTS='y'
fi

if [[ "$INITIALINSTALL" = [yY] ]] && [[ "$NGINX_PCRE_TWO" = [yY] || "$NGX_LDMOLD" = [yY] ]]; then
    GENERAL_DEVTOOLSETGCC='y'
    ngx_devtoolset_starttime=$(TZ=UTC date +%s.%N)
    enable_devtoolset || { NGX_CONFIGURE_ERR=1; return 1; }
    ngx_devtoolset_endtime=$(TZ=UTC date +%s.%N)
    funct_nginxconfigure_enable_devtoolset_install_time=$(echo "scale=2;$ngx_devtoolset_endtime - $ngx_devtoolset_starttime"|bc )
    echo
    echo "funct_nginxconfigure: enable devtoolset completed in $funct_nginxconfigure_enable_devtoolset_install_time seconds"
    echo
fi

# ensure HTTP/3 UDP port 443 is open
if [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
  if [[ ! "$(grep 'UDP_IN =' /etc/csf/csf.conf | grep -o '443')" ]]; then
    csf --profile backup http3_udp_in
    # csf --profile list
    sed -i "s/UDP_IN = \"/UDP_IN = \"443,/g" /etc/csf/csf.conf
    grep 'UDP_IN =' /etc/csf/csf.conf | grep -o '443'
    csf -ra >/dev/null 2>&1
  fi
  if [[ ! "$(grep 'UDP_OUT =' /etc/csf/csf.conf | grep -o '443')" ]]; then
    csf --profile backup http3_udp_out
    # csf --profile list
    sed -i "s/UDP_OUT = \"/UDP_OUT = \"443,/g" /etc/csf/csf.conf
    grep 'UDP_OUT =' /etc/csf/csf.conf | grep -o '443'
    csf -ra >/dev/null 2>&1
  fi
  if [[ ! "$(grep 'UDP6_IN =' /etc/csf/csf.conf | grep -o '443')" ]]; then
    csf --profile backup http3_udp6_in
    # csf --profile list
    sed -i "s/UDP6_IN = \"/UDP6_IN = \"443,/g" /etc/csf/csf.conf
    grep 'UDP6_IN =' /etc/csf/csf.conf | grep -o '443'
    csf -ra >/dev/null 2>&1
  fi
  if [[ ! "$(grep 'UDP6_OUT =' /etc/csf/csf.conf | grep -o '443')" ]]; then
    csf --profile backup http3_udp6_out
    # csf --profile list
    sed -i "s/UDP6_OUT = \"/UDP6_OUT = \"443,/g" /etc/csf/csf.conf
    grep 'UDP6_OUT =' /etc/csf/csf.conf | grep -o '443'
    csf -ra >/dev/null 2>&1
  fi
fi

if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
  OPENSSL_VERSION_CUSTOMCONFIG=$(awk -F "'" '/^OPENSSL_VERSION=/ {print $2}' "${CONFIGSCANBASE}/custom_config.inc")
  if [[ "${OPENSSL_VERSION}" = '1.1.0j' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0j' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0i' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0h' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0g' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0f' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0e' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0d' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0c' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0b' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0a' ]]; then
    # force old OpenSSL 1.1.0 branch versions to newer
    # 1.1.1 branch if detected as some folks hardcode override
    # OPENSSL_VERSION variable in /etc/centminmod/custom_config.inc
    # and forget to update them and over time they are out of sync
    # with OPENSSL_VERSION updated and set in centmin.sh
    #
    # also OpenSSL 1.1.0j seems to be failing Nginx compiles so this
    # is a workaround to jump to 1.1.1a working version for now
    OPENSSL_VERSION="$OPENSSL_VERSION_OLDOVERRIDE"
    OPENSSL_LINKFILE="openssl-${OPENSSL_VERSION}.tar.gz"
    OPENSSL_LINK="https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/${OPENSSL_LINKFILE}"
  fi
fi

ECNISTP_CHECK=$(gcc -dM -E - </dev/null | grep __SIZEOF_INT128__)
ECNISTP_ENDIAN=$(echo -n I | od -to2 | awk 'FNR==1{ print substr($2,6,1)}')
if [[ "$ECNISTP_ENDIAN" -ne '1' ]]; then
  unset ECNISTP_CHECK
fi

if [[ "$NGINX_COMPILE_EXPORT" = [yY] ]]; then
  NGINX_EXPORTLD_OPT='-Wl,-E '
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

if [[ "$NGX_LDMOLD" = [yY] ]]; then
  mold_check
fi
if [[ "$NGINX_MODSECURITY" = [yY] ]]; then
  # Nginx PCRE2 incompatible with current ModSecurity
  # https://github.com/SpiderLabs/ModSecurity-nginx/issues/261
  NGINX_PCRE_TWO='n'
fi
if [[ "$ORESTY_LUANGINX" = [yY] ]]; then
  # Nginx PCRE2 incompatible with current Openresrt Nginx Lua module
  # https://github.com/openresty/lua-nginx-module/issues/1984
  NGINX_PCRE_TWO='n'
fi
# Classify the library selected for this build, keeping QuicTLS separate.
local nginx_openssl_version="$OPENSSL_VERSION"
if [[ "$LIBRESSL_SWITCH" = [yY] || "$BORINGSSL_SWITCH" = [yY] || "$AWS_LC_SWITCH" = [yY] ]]; then
  nginx_openssl_version=""
elif [[ "$ngver" = quic || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
  nginx_openssl_version="$OPENSSL_QUIC_VERSION"
elif [[ "$OPENSSL_SYSTEM_USE" = [yY] ]]; then
  nginx_openssl_version=""
fi
if [[ "$NGINX_KTLS" = [yY] && "$KERNEL_NUMERICVER" -ge '5002000000' ]] && [[ "$nginx_openssl_version" = 3.* || "$nginx_openssl_version" = 4.0.* ]]; then
  KTLS_BUILD_TAG='-ktls'
  NGINX_KTLS_OPT=' enable-ktls'
  NGINX_KTLS_OPT_ALT='enable-ktls'
  echo
  echo "NGINX_KTLS_OPT=$NGINX_KTLS_OPT"
else
  KTLS_BUILD_TAG=""
  NGINX_KTLS_OPT=""
  NGINX_KTLS_OPT_ALT=""
  echo
  echo "NGINX_KTLS_OPT=$NGINX_KTLS_OPT"
fi

# openssl 1.1.1 quictls fork for nginx-quic HTTP/3 builds
if [[ "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]] && [[ "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] ]]; then
  if [[ "$NGINX_QUIC_RPMS" = [yY] && ! -f /opt/el-compat-quic/bin/openssl && "$CENTOS_SEVEN" -eq '7' ]]; then
    yum -y localinstall "$DIR_TMP/centmin-openssl11-quic-compat-1.1.1q-1.el7.x86_64.rpm"
  elif [[ "$NGINX_QUIC_RPMS" = [yY] && ! -f /opt/el-compat-quic/bin/openssl && "$CENTOS_EIGHT" -eq '8' ]]; then
    yum -y localinstall "$DIR_TMP/centmin-openssl11-quic-compat-1.1.1q-1.el8.x86_64.rpm"
  elif [[ "$NGINX_QUIC_RPMS" = [yY] && ! -f /opt/el-compat-quic/bin/openssl && "$CENTOS_NINE" -eq '9' ]]; then
    yum -y localinstall "$DIR_TMP/centmin-openssl11-quic-compat-1.1.1q-1.el9.x86_64.rpm"
  elif [[ "$NGINX_QUIC_RPMS" = [yY] && ! -f /opt/el-compat-quic/bin/openssl && "$CENTOS_TEN" -eq '10' ]]; then
    yum -y localinstall "$DIR_TMP/centmin-openssl11-quic-compat-1.1.1q-1.el10.x86_64.rpm"
  fi
  QUICTLS_LD=' -lssl -lcrypto '
  # QUICTLS_LD_OPT="-L../openssl-quic-nginx/lib ${QUICTLS_LD}"
  # QUICTLS_CC_OPT='-I../openssl-quic-nginx/include '
  # QUICTLS_RPATH='../openssl-quic-nginx/lib:'
  QUICTLS_LD_OPT="-L/opt/openssl-quic/lib${QUICTLS_LD}"
  QUICTLS_CC_OPT='-I/opt/openssl-quic/include '
  QUICTLS_RPATH='/opt/openssl-quic/lib:'
  if [[ "$NGINX_QUIC_HPACK_SUPPORT" != [yY] ]]; then
    NGINX_HPACK='n'
    NGINX_DYNAMICTLS='n'
  fi
  # if [ ! -f /opt/el-compat-quic/bin/openssl ]; then
  #   QUICTLS_LD_OPT=""
  #   QUICTLS_CC_OPT=""
  #   QUICTLS_RPATH=""
  #   QUICTLS_LD=""
  # fi
else
  QUICTLS_LD_OPT=""
  QUICTLS_CC_OPT=""
  QUICTLS_RPATH=""
  QUICTLS_LD=""
fi

  # adjustments for OpenSSL 1.1.0
  DETECTOPENSSL_ONEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2)
  DETECTOPENSSL_ONEONE=$(echo $OPENSSL_VERSION  | cut -d . -f1-3 | grep -o 1.1.1)
  if [[ "$DETECTOPENSSL_ONEZERO" = '1.1' ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' ]]; then
    echo "detected $OPENSSL_VERSION"
    WITHOPENSSL_OPT=""
    WITHOPENSSL_OPTECHO=""
  else
    WITHOPENSSL_OPT=""
    WITHOPENSSL_OPTECHO=""
  fi

  # override NGINX_OPENRESTY='n' if detected redis cache at nginx
  # level as it requires NGINX_OPENRESTY='y' for dependent nginx
  # modules provided by openresty
  if [[ -d /usr/local/nginx/conf/wpincludes && "$(find /usr/local/nginx/conf/wpincludes -type f -name "rediscache.*" >/dev/null 2>&1; echo $?)" -eq '0'  ]]; then
    NGINX_OPENRESTY='y'
  fi

  # fix no longer needed with lua-nginx 0.10.2+
  # https://github.com/openresty/lua-nginx-module/commit/b1a326eedf47b77e98b378fae1160e5340b75006
  #luaworkaroundfix

  #################################################################################
  ngx_dynamicfunction
  #################################################################################
  # modsecurity_install
  #################################################################################
  
# CUR_NGINXVER=$(nginx -v 2>&1 | awk -F '\\/' '{print $2}' |sed -e 's|\.|0|g' | head -n1)
# CUR_NGINXUPGRADEVER=$(echo $ngver |sed -e 's|\.|0|g' | head -n1)
# SET_NGINXVER=$(echo ${NGINX_VERSION} |sed -e 's|\.|0|g' | head -n1)

    # assign NGX_VEREVAL nginx version based on if it's an initial
    # centmin mod fresh install or a nginx upgrade run
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      NGX_VEREVAL=${CUR_NGINXUPGRADEVER}
    else
      NGX_VEREVAL=${SET_NGINXVER}
    fi

if [[ "$GPERFTOOLS_SOURCEINSTALL" = [yY] ]]; then
  # lsof -n | grep tcmalloc >/dev/null 2>&1; echo $?
  GPERFOPT=" --with-google_perftools_module"
  mkdir -p /var/tmp/tcmalloc
  chown -R nginx:nginx /var/tmp/tcmalloc
cat > "/usr/local/nginx/conf/gperftools.conf" <<GPF
google_perftools_profiles /var/tmp/tcmalloc;
GPF

  if [ -f /usr/local/nginx/conf/nginx.conf ]; then
    GPERFINCLUDE_CHECK=$(grep '^include /usr/local/nginx/conf/gperftools.conf;' /usr/local/nginx/conf/nginx.conf)

    if [[ ! -z "$GPERFINCLUDE_CHECK" ]]; then
      sed -i 's/^#include \/usr\/local\/nginx\/conf\/gperftools.conf;/include \/usr\/local\/nginx\/conf\/gperftools.conf;/g' /usr/local/nginx/conf/nginx.conf
    elif [[ -z "$GPERFINCLUDE_CHECK" ]]; then
      sed -i 's/pcre_jit on;/pcre_jit on; \ninclude \/usr\/local\/nginx\/conf\/gperftools.conf;/g' /usr/local/nginx/conf/nginx.conf
    fi
  fi
else
  GPERFOPT=""
  if [ -f /usr/local/nginx/conf/nginx.conf ]; then
    sed -i 's|^include \/usr\/local\/nginx\/conf\/gperftools.conf|#include \/usr\/local\/nginx\/conf\/gperftools.conf|g' /usr/local/nginx/conf/nginx.conf
  fi
fi

if [[ "$NGINX_ZLIBNG" = [yY] && "$(uname -m)" = 'x86_64' ]]; then
  zlibng_install
  ZLIBNG_OPT=' --with-zlib=../zlib-ng'
  CLOUDFLARE_ZLIB='n'
  NGINX_ZLIBCUSTOM='n'
else
  ZLIBNG_OPT=""
fi

if [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' || "$CENTOS_SIX" = '6' ]]; then

  if [[ "$ngver" && "$ngver" = 'master-google' ]]; then
    DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-$ngver/src/core/nginx.h")
    NGX_HPACK_OPT=""
    NGINX_HPACK='n'
  elif [[ "$ngver" && "$ngver" = 'quic' || "$NGINX_QUIC_SUPPORT" = [yY] ]]; then
    if [ "$ngver" ]; then
      if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
        DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/freenginx-$ngver/src/core/nginx.h")
      else
        DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-$ngver/src/core/nginx.h")
      fi
      echo "NGINX_QUIC_SUPPORT=y DETECT_NGXVER=$DETECT_NGXVER"
    else
      if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
        DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/freenginx-${NGINX_VERSION}/src/core/nginx.h")
      else
        DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-${NGINX_VERSION}/src/core/nginx.h")
      fi
      echo "NGINX_QUIC_SUPPORT=y DETECT_NGXVER=$DETECT_NGXVER"
    fi
    if [[ "$NGINX_QUIC_HPACK_SUPPORT" != [yY] ]]; then
      NGX_HPACK_OPT=""
      NGINX_HPACK='n'
    fi
  elif [ "$ngver" ]; then
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/freenginx-$ngver/src/core/nginx.h")
    else
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-$ngver/src/core/nginx.h")
    fi
    echo "DETECT_NGXVER=$DETECT_NGXVER"
  else
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/freenginx-${NGINX_VERSION}/src/core/nginx.h")
    else
      DETECT_NGXVER=$(awk '/define nginx_version  / {print $3}' "/svr-setup/nginx-${NGINX_VERSION}/src/core/nginx.h")
    fi
    echo "DETECT_NGXVER=$DETECT_NGXVER"
  fi

  # Upstream added OpenSSL 4.0 API compatibility in Nginx 1.29.8.
  if [[ "$nginx_openssl_version" = 4.0.* && "$OPENSSL_SYSTEM_USE" != [yY] && "$LIBRESSL_SWITCH" != [yY] && "$BORINGSSL_SWITCH" != [yY] && "$AWS_LC_SWITCH" != [yY] && "$DETECT_NGXVER" -lt 1029008 ]]; then
    echo "ERROR: OpenSSL 4.0 requires Nginx 1.29.8 or newer." >&2
    NGX_CONFIGURE_ERR=1
    return 1
  fi

  if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && "$NGINX_PCRE_DYNAMIC" = [yY] && -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre2-8.so)" ]]; then
    pcre_two_dir_check || return $?
    source_pcre_two_install || return $?
    PCRE_TWO_RPATH='/usr/local/nginx-dep/lib:'
    PCRE_TWO_LD=' -lpcre2-8'
  elif [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && "$NGINX_PCRE_DYNAMIC" = [yY] && ! -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre2-8.so)" ]]; then
    pcre_two_dir_check || return $?
    source_pcre_two_install || return $?
    PCRE_TWO_RPATH='/usr/local/nginx-dep/lib:'
    PCRE_TWO_LD=' -lpcre2-8'
  fi
  if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] ]]; then
    PCRETWO_DISABLEOPT=''
    echo
    echo "--------------------------------"
    echo "Nginx PCRE2 config check #1:"
    echo "--------------------------------"
    echo "DETECT_NGXVER=$DETECT_NGXVER"
    echo "NGINX_PCRE_DYNAMIC=$NGINX_PCRE_DYNAMIC"
    echo "NGINX_PCRE_TWO=$NGINX_PCRE_TWO"
    echo "PCRETWO_DISABLEOPT=$PCRETWO_DISABLEOPT"
    echo "NGINX_MIMALLOC=$NGINX_MIMALLOC"
    echo "NGINX_MIMALLOC_VERSION=$NGINX_MIMALLOC_VERSION"
    if [ -f /etc/centminmod/custom_config.inc ]; then
      echo "Check /etc/centminmod/custom_config.inc relevant variables:"
      grep -E 'NGINX_PCRE|NGINX_MODSECURITY|ORESTY_LUANGINX' /etc/centminmod/custom_config.inc
    fi
    echo
    echo "ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'"
    ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'
    echo
  elif [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" != [yY] ]]; then
    PCRETWO_DISABLEOPT=' --without-pcre2'
    echo
    echo "--------------------------------"
    echo "Nginx PCRE config check #1:"
    echo "--------------------------------"
    echo "DETECT_NGXVER=$DETECT_NGXVER"
    echo "NGINX_PCRE_DYNAMIC=$NGINX_PCRE_DYNAMIC"
    echo "NGINX_PCRE_TWO=$NGINX_PCRE_TWO"
    echo "PCRETWO_DISABLEOPT=$PCRETWO_DISABLEOPT"
    echo "NGINX_MIMALLOC=$NGINX_MIMALLOC"
    echo "NGINX_MIMALLOC_VERSION=$NGINX_MIMALLOC_VERSION"
    if [ -f /etc/centminmod/custom_config.inc ]; then
      echo "Check /etc/centminmod/custom_config.inc relevant variables:"
      grep -E 'NGINX_PCRE|NGINX_MODSECURITY|ORESTY_LUANGINX' /etc/centminmod/custom_config.inc
    fi
    echo
    echo "ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'"
    ls -lAhrt /usr/local/nginx-dep/lib | grep -E 'libpcre.so|libpcre2-8.so'
    echo
  fi

  # if openssl 1.1.1 breaks HPACK patching
  # if [[ "$TLSONETHREE_DETECT" = [yY] ]]; then
  #   NGINX_HPACK='n'
  #   NGX_HPACK_OPT=""
  # fi
  # DETECTOPENSSL_ONEZERO=$(echo $OPENSSL_VERSION  | cut -d . -f1-2)
  # if [[ "$DETECTOPENSSL_ONEZERO" = '1.0' ]]; then
  #   NGINX_HPACK='n'
  #   NGX_HPACK_OPT=""
  # fi

  if [[ "$NGINX_IOURING_PATCH_BETA" = [yY] && "$DETECT_NGXVER" -gt '1017000' && "$KERNEL_NUMERICVER" -ge '5001000000' ]]; then
    NGX_IORING_OPT=' --with-file-aio'
  fi

  # if [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -ge '1013006' && "$DETECT_NGXVER" -lt '1013009' ]]; then
  if [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -ge '1013006' && "$DETECT_NGXVER" -lt '1013010' ]]; then
    NGX_HPACK_OPT=' --with-http_v2_hpack_enc'
  elif [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -ge '1013010' && "$DETECT_NGXVER" -le '1013012' ]]; then
    NGX_HPACK_OPT=' --with-http_v2_hpack_enc'
  elif [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -eq '1014000' ]]; then
    NGX_HPACK_OPT=' --with-http_v2_hpack_enc'
  elif [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -ge '1015000' && "$DETECT_NGXVER" -le '1015007' ]]; then
    NGX_HPACK_OPT=' --with-http_v2_hpack_enc'
  elif [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -ge '1015008' && "$DETECT_NGXVER" -le '1017010' ]]; then
    NGX_HPACK_OPT=' --with-http_v2_hpack_enc'
  elif [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -ge '1017011' && "$DETECT_NGXVER" -le '1019010' ]]; then
    NGX_HPACK_OPT=' --with-http_v2_hpack_enc'
  elif [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -ge '1020000' && "$DETECT_NGXVER" -le '1020001' ]]; then
    NGX_HPACK_OPT=' --with-http_v2_hpack_enc'
  elif [[ "$NGINX_HPACK" = [yY] && "$DETECT_NGXVER" -ge '1021000' && "$DETECT_NGXVER" -le "$NGINX_HPACK_ALLOWED_VER" ]]; then
    NGX_HPACK_OPT=' --with-http_v2_hpack_enc'
  else
    NGX_HPACK_OPT=""
  fi

  if [[ "$NGINX_PRIORITIZECHACHA" = [yY] && "$DETECT_NGXVER" -ge '1015004' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
    ngx_prioritizechacha_patch
  fi

  if [[ "$NGINX_HTTPPUSHx" = [yY] ]]; then
    NGINX_HTTP2='y'
    ngx_httppush_patch
    HTTP_PUSHOPT=' --add-module=../http2-push-nginx-module'
  else
    HTTP_PUSHOPT=""
  fi

  if [[ "$NGINX_TLS_FINGERPRINT" = [yY] ]]; then
    echo
    cecho "WARNING: NGINX_TLS_FINGERPRINT='y' JA3 nginx-ssl-fingerprint module is deprecated, it needs a patched OpenSSL 1.1.1 source build" $boldyellow
    cecho "WARNING: use lua-resty-ja4 JA4 fingerprints instead (ORESTY_LUAJA4='y' with ORESTY_LUANGINX='y'), no nginx or OpenSSL patch needed" $boldyellow
    echo
  fi
  if [[ "$NGINX_TLS_FINGERPRINT" = [yY] && "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$OPENSSL_SYSTEM_USE" != [yY] && "$AWS_LC_SWITCH" = [nN] && "$LIBRESSL_SWITCH" = [nN] && "$BORINGSSL_SWITCH" = [nN] && "$ngver" != 'quic' && "$NGINX_QUIC_SUPPORT" != [yY] ]]; then
    # only proceed when nginx links the source built OpenSSL 1.1.1 that
    # opensslpatches() patches (inc/openssl_install.inc). The patched nginx calls
    # SSL_client_hello_get_ja3_data(), which system OpenSSL, AWS-LC, LibreSSL,
    # BoringSSL and quicTLS lack, so the nginx link would fail on those builds
    ngx_fingerprint_patch
    if grep -q 'fp_ja3_data' src/event/ngx_event_openssl.h 2>/dev/null; then
      HTTP_FINGERPRINTOPT=' --add-module=../nginx-ssl-fingerprint'
    else
      cecho "NGINX_TLS_FINGERPRINT='y' skipped: nginx_fingerprint.patch did not apply to this nginx source" $boldyellow
      HTTP_FINGERPRINTOPT=""
    fi
  else
    if [[ "$NGINX_TLS_FINGERPRINT" = [yY] ]]; then
      cecho "NGINX_TLS_FINGERPRINT='y' skipped: nginx does not link a source built OpenSSL 1.1.1 (system OpenSSL, AWS-LC, LibreSSL, BoringSSL or QUIC build)" $boldyellow
    fi
    HTTP_FINGERPRINTOPT=""
  fi

  echo
  echo "before routine NGINX_SLICE=$NGINX_SLICE"
  echo
  if [[ "$NGINX_SLICE" = [yY] ]]; then
    NGXSLICEOPT=' --with-http_slice_module'
  else
    NGXSLICEOPT=""
  fi

  echo
  echo "before routine NGINX_RTMP=$NGINX_RTMP"
  echo "before routine NGINX_RTMP_HTTPFLV=$NGINX_RTMP_HTTPFLV"
  echo
  NGX_RTMP_HTTPFLVDIR=""
  if [[ "$NGINX_RTMP_HTTPFLV" = [yY] ]]; then
    # nginx-http-flv-module registers the same ngx_rtmp_* modules as arut
    # nginx-rtmp-module, so it is built instead of it and never with it
    if [[ "$NGINX_RTMP" = [yY] ]]; then
      echo
      cecho "WARNING: NGINX_RTMP='y' (or NGINX_VIDEO='y') and NGINX_RTMP_HTTPFLV='y' are both set" $boldyellow
      cecho "WARNING: building nginx-http-flv-module ${NGINX_RTMP_HTTPFLVVER} instead of arut nginx-rtmp-module, the two cannot be built together" $boldyellow
      echo
    fi
    if nginx_extra_tarball "$NGX_RTMP_HTTPFLVLINKFILE" "$NGX_RTMP_HTTPFLVLINK" "$NGX_RTMP_HTTPFLV_SHA256"; then
      NGX_RTMP_HTTPFLVDIR="$NGX_EXTRA_TARBALLDIR"
    else
      cecho "Error: NGINX_RTMP_HTTPFLV='y' nginx-http-flv-module ${NGINX_RTMP_HTTPFLVVER} download failed" $boldyellow
      NGX_CONFIGURE_ERR=1
      return 1
    fi
  elif [[ "$NGINX_RTMP" = [yY] ]]; then
    if [[ ! -d "${DIR_TMP}/nginx-rtmp-module" ]]; then
      echo
      echo "download nginx-rtmp-module from github"
      pushd "$DIR_TMP"
      time git clone https://github.com/arut/nginx-rtmp-module
      echo
      popd
    elif [[ -d "${DIR_TMP}/nginx-rtmp-module" && -d "${DIR_TMP}/nginx-rtmp-module/.git" ]]; then
      echo
      echo "get latest updates nginx-rtmp-module from github"
      pushd "${DIR_TMP}/nginx-rtmp-module"
      git stash
      git pull
      git log -1
      echo
      popd
    fi
  fi

  if [[ "$NGINX_DEBUG" = [yY] ]]; then
    NGINX_DEBUGOPT=' --with-debug'
    STRIPNGINX=n
  else
    NGINX_DEBUGOPT=""
  fi

  if [[ "$DETECT_NGXVER" -ge '1011005' && "$NGINX_STREAMSSLPREREAD" = [yY] ]]; then
    STREAM_SSLPREREADOPT=" --with-stream_ssl_preread_module"
  else
    STREAM_SSLPREREADOPT=""
  fi

  echo
  echo "before routine NGINX_HTTP2=$NGINX_HTTP2"
  echo
  if [[ "$NGINX_HTTP2" = [yY] ]]; then  
    # only apply Nginx HTTP/2 if Nginx version is >= 1.9.3 and <1.9.5 OR >= 1.9.5
    if [[ "$DETECT_NGXVER" -ge '1009003' && "$DETECT_NGXVER" -lt '1009005' ]] || [[ "$DETECT_NGXVER" -ge '1009005' ]] || [[ "$NGX_VEREVAL" = 'master' ]] || [[ "$NGX_VEREVAL" = 'quic' ]] || [[ "$NGX_VEREVAL" = 'master-google' ]]; then
      if [[ "$NGINX_SPDYPATCHED" = [yY] ]]; then
        NGINX_SPDY=y
        HTTPTWOOPT=' --with-http_spdy_module --with-http_v2_module'
      else
        NGINX_SPDY=n
        if [[ "$ngver" = 'quic' ]] || [[ "$NGINX_QUIC_SUPPORT" = [yY] && "$DETECT_NGXVER" -ge '1025000' ]] || [[ "$AWS_LC_SWITCH" = [yY] && "$DETECT_NGXVER" -ge '1027000' ]] || [[ "$ngver" = 'angie' && "$DETECT_NGXVER" -ge '1025000' ]]; then
          if [[ "$NGINX_QUIC_DEBUG" = [yY] ]]; then
            HTTPTWOOPT=' --with-debug --with-http_v2_module --with-http_v3_module'
            NGINX_DEBUG_QUIC_OPT=' -DNGX_QUIC_DEBUG_PACKETS -DNGX_QUIC_DEBUG_FRAMES -DNGX_QUIC_DEBUG_CRYPTO '
            # HTTPTWOOPT=' --with-http_v3_module'
          else
            HTTPTWOOPT=' --with-http_v2_module --with-http_v3_module'
            NGINX_DEBUG_QUIC_OPT=""
          fi
        else
          HTTPTWOOPT=' --with-http_v2_module'
        fi
      fi
    fi
  else
    echo "no NGINX_HTTP2='y' #1"
    HTTPTWOOPT=""
    if [[ "$DETECT_NGXVER" -lt '1009003' ]]; then
      NGINX_SPDY=y
    fi
  fi

  echo
  echo "before routine NGINX_REALIP=$NGINX_REALIP"
  echo
  if [[ "$NGINX_REALIP" = [yY] ]]; then
    REALIPOPT=' --with-http_realip_module'
  else
    REALIPOPT=""
  fi

  echo
  echo "before routine NGINX_RDNS=$NGINX_RDNS"
  echo
  if [[ "$NGINX_RDNS" = [yY] ]]; then
    cd "$DIR_TMP"
    rm -rf nginx-http-rdns
    time git clone https://github.com/flant/nginx-http-rdns.git nginx-http-rdns
    RDNSOPT=" --add-module=../nginx-http-rdns"
  else
    RDNSOPT=""
  fi  

  echo
  echo "before routine NGINX_STUBSTATUS=$NGINX_STUBSTATUS"
  echo
  if [[ "$NGINX_STUBSTATUS" = [yY] ]]; then
    STUBSTATUSOPT=" --with-http_stub_status_module"
  else
    STUBSTATUSOPT=""
  fi  

  echo
  echo "before routine NGINX_SUB=$NGINX_SUB"
  echo
  if [[ "$NGINX_SUB" = [yY] ]]; then
    SUBOPT=" --with-http_sub_module"
  else
    SUBOPT=""
  fi  

  echo
  echo "before routine NGINX_ADDITION=$NGINX_ADDITION"
  echo
  if [[ "$NGINX_ADDITION" = [yY] ]]; then
    ADDITIONOPT=" --with-http_addition_module"
  else
    ADDITIONOPT=""
  fi

  echo
  echo "before routine NGINX_TESTCOOKIE=$NGINX_TESTCOOKIE"
  echo
  if [[ "$NGINX_TESTCOOKIE" = [yY] ]]; then
    NGINX_TESTCOOKIEGIT='y'
    NGX_TESTCOOKIEDIR='testcookie-nginx-module'
    if [[ "$NGINX_TESTCOOKIEGIT" = [yY] ]]; then
      pushd "$DIR_TMP"
      rm -rf testcookie-nginx-module
      time git clone -b master --depth=1 https://github.com/kyprizel/testcookie-nginx-module
      popd
    fi
    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/headers-more-nginx-module#installation
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_TESTCOOKIE" = [yY] ]]; then
      if [[ "$NGINX_TESTCOOKIEGIT" = [yY] ]]; then
        TESTCOOKIEOPT=" --add-dynamic-module=../testcookie-nginx-module"
      else
        TESTCOOKIEOPT=" --add-dynamic-module=../$NGX_TESTCOOKIEDIR"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_testcookie_access_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_testcookie_access_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_testcookie_access_module.so.old
      fi
    else
      if [[ "$NGINX_TESTCOOKIEGIT" = [yY] ]]; then
        TESTCOOKIEOPT=" --add-module=../testcookie-nginx-module"
      else
        TESTCOOKIEOPT=" --add-module=../$NGX_TESTCOOKIEDIR"
      fi
      # if NGXDYNAMIC_TESTCOOKIE='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_testcookie_access_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_TESTCOOKIE='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_testcookie_access_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_testcookie_access_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_testcookie_access_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_testcookie_access_module.so.old
      fi
    fi
  else
    TESTCOOKIEOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_testcookie_access_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_testcookie_access_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_testcookie_access_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_testcookie_access_module.so.old
      fi
  fi

  echo
  echo "before routine NGINX_LENGTHHIDE=$NGINX_LENGTHHIDE"
  echo
  if [[ "$NGINX_LENGTHHIDE" = [yY] ]]; then
    NGINX_LENGTHHIDEGIT='y'
    NGX_HIDELENGTHDIR='nginx-length-hiding-filter-module'
    if [[ "$NGINX_LENGTHHIDEGIT" = [yY] ]]; then
      pushd "$DIR_TMP"
      rm -rf nginx-length-hiding-filter-module
      time git clone -b master --depth=1 https://github.com/nulab/nginx-length-hiding-filter-module nginx-length-hiding-filter-module
      popd
    fi
    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/headers-more-nginx-module#installation
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_HIDELENGTH" = [yY] ]]; then
      if [[ "$NGINX_LENGTHHIDEGIT" = [yY] ]]; then
        HIDELENGTHOPT=" --add-dynamic-module=../nginx-length-hiding-filter-module"
      else
        HIDELENGTHOPT=" --add-dynamic-module=../$NGX_HIDELENGTHDIR"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_length_hiding_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so.old
      fi
    else
      if [[ "$NGINX_LENGTHHIDEGIT" = [yY] ]]; then
        HIDELENGTHOPT=" --add-module=../nginx-length-hiding-filter-module"
      else
        HIDELENGTHOPT=" --add-module=../$NGX_HIDELENGTHDIR"
      fi
      # if NGXDYNAMIC_HIDELENGTH='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_HIDELENGTH='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so.old
      fi
    fi
  else
    HIDELENGTHOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_length_hiding_filter_module.so.old
      fi
  fi

  echo
  echo "before routine NGINX_IMAGEFILTER=$NGINX_IMAGEFILTER"
  echo
  if [[ "$NGINX_IMAGEFILTER" = [yY] ]]; then
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_IMAGEFILTER" = [yY] ]]; then
      IMAGEFILTEROPT=" --with-http_image_filter_module=dynamic"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_image_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so.old
      fi
    else
      IMAGEFILTEROPT=" --with-http_image_filter_module"
      # if NGXDYNAMIC_IMAGEFILTER='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_IMAGEFILTER='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so.old
      fi
    fi
  else
    IMAGEFILTEROPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so.old
      fi
  fi

  echo
  echo "before routine NGINX_XSLT=$NGINX_XSLT"
  echo
  if [[ "$NGINX_XSLT" = [yY] ]]; then
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_XSLT" = [yY] ]]; then
      NGXXSLTOPT=" --with-http_xslt_module=dynamic"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_xslt_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_xslt_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_filter_module.so.old
      fi
    else
      NGXXSLTOPT=" --with-http_xslt_module"
      # if NGXDYNAMIC_XSLT='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_XSLT='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_xslt_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_xslt_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_filter_module.so.old
      fi
    fi
  else
    NGXXSLTOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_xslt_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_xslt_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_filter_module.so.old
      fi
  fi

  echo
  echo "before routine NGINX_PERL=$NGINX_PERL"
  echo
  if [[ "$NGINX_PERL" = [yY] ]]; then
    if [ ! -f /usr/share/perl5/ExtUtils/Embed.pm ]; then
      time $YUMDNFBIN -q -y install perl-ExtUtils-Embed
    fi
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_PERL" = [yY] ]]; then
      NGXPERLOPT=" --with-http_perl_module=dynamic"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_perl_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_perl_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so.old
      fi
    else
      NGXPERLOPT=" --with-http_perl_module"
      # if NGXDYNAMIC_PERL='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_PERL='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_perl_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_perl_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so.old
      fi
    fi
  else
    NGXPERLOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_perl_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_perl_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so.old
      fi
  fi

  if [[ "$NGINX_CACHEPURGE" = [yY] ]]; then
    # ngx_cachepurge_patch
    NGX_CACHEPURGEDIR=$(tar -tzf "$DIR_TMP/${NGX_CACHEPURGEFILE}" | head -1 | cut -f1 -d"/")
    ngx_cachepurge_freenginx_fix
    CACHEPURGEOPT=" --add-module=../$NGX_CACHEPURGEDIR"
  else
    CACHEPURGEOPT=""
  fi

  echo
  echo "before routine NGINX_ACCESSKEY=$NGINX_ACCESSKEY"
  echo
  if [[ "$NGINX_ACCESSKEY" = [yY] ]]; then
    ACCESSKEYOPT=" --add-module=../nginx-accesskey-2.0.3"
  else
    ACCESSKEYOPT=""
  fi    

  echo
  echo "before routine NGINX_HTTPCONCAT=$NGINX_HTTPCONCAT"
  echo
  if [[ "$NGINX_HTTPCONCAT" = [yY] ]]; then
    NGX_CONCATDIR=$(tar -tzf "$DIR_TMP/${NGX_CONCATLINKFILE}" | head -1 | cut -f1 -d"/")
    HTTPCONCATOPT=" --add-module=../$NGX_CONCATDIR"
  else
    HTTPCONCATOPT=""
  fi

  echo
  echo "before routine ORESTY_HEADERSMORE=$ORESTY_HEADERSMORE"
  echo
  if [[ "$ORESTY_HEADERSMORE" = [yY] ]]; then
    NGX_HEADERSMOREDIR=$(tar -tzf "$DIR_TMP/${NGX_HEADERSMORELINKFILE}" | head -1 | cut -f1 -d"/")
    # gitmaster option
    if [[ "$ORESTY_HEADERSMOREGIT" = [yY] ]]; then
      pushd "$DIR_TMP"
      rm -rf headers-more-nginx-module-master
      time git clone -b master --depth=1 https://github.com/openresty/headers-more-nginx-module.git headers-more-nginx-module-master
      popd
    fi
    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/headers-more-nginx-module#installation
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_HEADERSMORE" = [yY] ]]; then
      if [[ "$ORESTY_HEADERSMOREGIT" = [yY] ]]; then
        HEADERSMOREOPT=" --add-dynamic-module=../headers-more-nginx-module-master"
      else
        HEADERSMOREOPT=" --add-dynamic-module=../$NGX_HEADERSMOREDIR"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_headers_more_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old
      fi
    else
      if [[ "$ORESTY_HEADERSMOREGIT" = [yY] ]]; then
        HEADERSMOREOPT=" --add-module=../headers-more-nginx-module-master"
      else
        HEADERSMOREOPT=" --add-module=../$NGX_HEADERSMOREDIR"
      fi
      # if NGXDYNAMIC_HEADERSMORE='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_HEADERSMORE='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old
      fi
    fi
  else
    HEADERSMOREOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old
      fi
  fi

  if [[ "$NGINX_HTTPREDIS" = [yY] ]]; then
    NGX_HTTPREDISDIR=$(tar -tzf "$DIR_TMP/${NGX_HTTPREDISLINKFILE}" | head -1 | cut -f1 -d"/")
    HTTPREDISOPT=" --add-module=../$NGX_HTTPREDISDIR"
  else
    HTTPREDISOPT=""
  fi

  if [[ "$NGINX_AUTHREQ" = [yY] ]]; then
    AUTHREQOPT=' --with-http_auth_request_module'
  else
    AUTHREQOPT=""
  fi

  # ngx_http_json_module (json_set) arrived in nginx 1.31.5 and is static only.
  # Angie and freenginx have no such module and their configure rejects the switch
  if [[ "$NGINX_JSON" = [yY] && "$ngver" != 'angie' && "$FREENGINX_INSTALL" != [yY] && "$DETECT_NGXVER" -ge '1031005' ]]; then
    HTTP_JSONOPT=' --with-http_json_module'
  else
    HTTP_JSONOPT=""
  fi
  angie_acme_switch

  if [[ "$LIBRESSL_SWITCH" = [yY] ]]; then
    OPENSSL_SYSTEM_USE='n'
    LIBRESSLDIR=$(tar -tzf "$DIR_TMP/${LIBRESSL_LINKFILE}" 2>&1 | head -1 | cut -f1 -d"/" | grep libressl)
    LIBRESSLOPT=" --with-openssl=../$LIBRESSLDIR"
    OPENSSLOPT=""
    BORINGSSLOPT=""
    LRT='-lrt '
    LIBRESSL_RPATH="/opt/libressl/lib:"
    LIBRESSL_LIBOPT="-L/opt/libressl/lib -lcrypto -lssl "
    LIBRESSLINC_OPT="-I/opt/libressl/include/openssl "
  elif [[ "$AWS_LC_SWITCH" = [yY] ]]; then
    # https://github.com/aws/aws-lc
    OPENSSL_SYSTEM_USE='n'
    LIBRESSLOPT=""
    OPENSSLOPT=""
    BORINGSSL_RPATH=""
    BORINGSSL_LIBOPT=""
    BORINGSSLINC_OPT=""
    # LRT=""
    LRT='-lrt '
    AWS_LC_RPATH="${AWS_LC_DIR:-/opt}/aws-lc-install/lib64:"
    AWS_LC_LIBOPT="-L${AWS_LC_DIR:-/opt}/aws-lc-install/lib64 -lcrypto -lssl "
    AWS_LC_INC_OPT="-I${AWS_LC_DIR:-/opt}/aws-lc-install/include "
  elif [[ "$BORINGSSL_SWITCH" = [yY] ]]; then
    OPENSSL_SYSTEM_USE='n'
    LIBRESSLOPT=""
    OPENSSLOPT=""
    AWS_LC_RPATH=""
    AWS_LC_LIBOPT=""
    AWS_LC_INC_OPT=""
    # LRT=""
    LRT='-lrt '
    # BORINGSSLOPT=" --with-openssl=${BORINGSSL_DIR}/boringssl"
    BORINGSSL_RPATH="${BORINGSSL_DIR}/boringssl/.openssl/lib:"
    BORINGSSL_LIBOPT="-L${BORINGSSL_DIR}/boringssl/.openssl/lib -lcrypto -lssl "
    BORINGSSLINC_OPT="-I${BORINGSSL_DIR}/boringssl/.openssl/include "
    # openresty set-misc nginx module not compatible with boringssl
    # https://community.centminmod.com/threads/15406/
    #ORESTY_SETMISC='n'
    #NGINX_STREAM='n'
    #SETMISCOPT=""
  else
    if [ "$NOSOURCEOPENSSL" == 'n' ]; then
      OPENSSLDIR=$(tar -tzf "$DIR_TMP/${OPENSSL_LINKFILE}" | head -1 | cut -f1 -d"/")
      LIBRESSLOPT=""
      BORINGSSLOPT=""
      if [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" != [yY] ]] || [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" = [yY] ]]; then
        echo 1a
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          OPENSSLOPT=" --with-openssl=../openssl-tls1.3"
          TLSTHREEOPT='y'
        else
          OPENSSLOPT=" --with-openssl=../openssl-tls1.3"
          OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
        fi
      elif [[ "$OPENSSL_SYSTEM_USE" = [yY] ]]; then
        OPENSSLOPT=""
        if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
          if [[ ! -d /usr/lib64/openssl11 || ! -d /usr/include/openssl11 ]]; then
            yum -y install openssl11 openssl11-devel openssl11-static openssl11-libs
          fi
          CC_OPENSSL11_OPT=' -I/usr/include/openssl11 '
          LD_OPENSSL11_OPT='-L/usr/lib64/openssl11 -lssl '
        fi
        echo "1a2 + OPENSSLOPT=${OPENSSLOPT}"
      elif [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$ORESTY_LUANGINX" != [yY] ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$ORESTY_LUANGINX" = [yY] ]]; then
        echo 1b
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          if [[ "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR --with-openssl-opt='enable-ec_nistp_64_gcc_128'"
          else
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          fi
          TLSTHREEOPT='y'
        else
          OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
        fi
      elif [[ "$NGINX_KTLS" = [yY] && "$KERNEL_NUMERICVER" -ge '5002000000' ]] && [[ "$nginx_openssl_version" = 3.* || "$nginx_openssl_version" = 4.0.* ]]; then
        OPENSSLOPT=" --with-openssl=../$OPENSSLDIR --with-openssl-opt='${NGINX_KTLS_OPT_ALT}'"
      else
        echo 1c
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          if [[ "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR --with-openssl-opt='enable-ec_nistp_64_gcc_128'"
          else
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          fi
        else
          OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
        fi
      fi
      LRT=""
    else
      # NOSOURCEOPENSSL=y
      OPENSSLDIR=$(tar -tzf "$DIR_TMP/${OPENSSL_LINKFILE}" | head -1 | cut -f1 -d"/")
      # export OPENSSL_BPATH=$DIR_TMP
      LIBRESSLOPT=""
      BORINGSSLOPT=""
      if [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" != [yY] ]] || [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" = [yY] ]]; then
        echo 2a
        OPENSSL_CUSTOMPATH='/opt/openssl-tls1.3'
        export STATICLIBSSL="${OPENSSL_CUSTOMPATH}"
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          OPENSSLOPT=" --with-openssl=../openssl-tls1.3"
          TLSTHREEOPT='y'
        else
          OPENSSLOPT=" --with-openssl=../openssl-tls1.3"
          OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
        fi
      elif [[ "$OPENSSL_SYSTEM_USE" = [yY] ]]; then
        echo "1 2a2 NOSOURCEOPENSSL=y + OPENSSL_SYSTEM_USE=y"
        OPENSSLOPT=""
        if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
          if [[ ! -d /usr/lib64/openssl11 || ! -d /usr/include/openssl11 ]]; then
            yum -y install openssl11 openssl11-devel openssl11-static openssl11-libs
          fi
          CC_OPENSSL11_OPT=' -I/usr/include/openssl11 '
          LD_OPENSSL11_OPT='-L/usr/lib64/openssl11 -lssl '
        fi
      elif [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$ORESTY_LUANGINX" != [yY] ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$ORESTY_LUANGINX" = [yY] ]]; then
        echo 2b
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          if [[ "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR --with-openssl-opt='enable-ec_nistp_64_gcc_128'"
          else
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          fi
          TLSTHREEOPT='y'
        else
          OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
        fi
      elif [[ "$OPENSSL_VERSION" = 3.* || "$OPENSSL_VERSION" = 4.0.* ]]; then
        OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
        if [[ "$(uname -m)" = x86_64 && "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
          OPENSSLOPT="$OPENSSLOPT --with-openssl-opt='enable-ec_nistp_64_gcc_128'"
        fi
        TLSTHREEOPT='y'
      elif [[ "$NGINX_KTLS" = [yY] && "$KERNEL_NUMERICVER" -ge '5002000000' ]] && [[ "$nginx_openssl_version" = 3.* || "$nginx_openssl_version" = 4.0.* ]]; then
        echo 2h
        OPENSSLOPT=" --with-openssl=../$OPENSSLDIR --with-openssl-opt='${NGINX_KTLS_OPT_ALT}'"
      else
        export STATICLIBSSL="${OPENSSL_CUSTOMPATH}"
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          if [[ "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR --with-openssl-opt='enable-ec_nistp_64_gcc_128'"
          else
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          fi
        else
          OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
        fi
        echo "2i + OPENSSLOPT=${OPENSSLOPT}"
      fi
      LRT=""
    fi
  fi

  echo
  echo "before routine NGINX_ZLIBCUSTOM=$NGINX_ZLIBCUSTOM"
  echo
  if [[ "$NGINX_ZLIBCUSTOM" = [yY] ]]; then
    ZLIBCUSTOM_DIR=$(tar -tzf "$DIR_TMP/${NGX_ZLIBLINKFILE}" 2>&1 | head -1 | cut -f1 -d"/" | grep zlib)
    ZLIBCUSTOM_OPT=" --with-zlib=../zlib-${NGINX_ZLIBVER}"
  fi

  CHECK_PCLMUL=$(gcc -c -Q -march=native --help=target | grep -E '[enabled]|mtune|march' | grep 'mpclmul' | grep -o enabled)

  if [[ "$NGINX_ZLIBNG" = [yY] && "$CLOUDFLARE_ZLIB" = [nN] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' ]]; then
    ZLIBCF_RPATH='/usr/local/zlib-ng/lib:'
    ZLIBCF_OPT='-L/usr/local/zlib-ng/lib '
    ZLIBCFINC_OPT='-I/usr/local/zlib-ng/include '
    ZLIBCUSTOM_OPT=" --with-zlib=../zlib-ng"
  fi

  if [[ "$CLOUDFLARE_ZLIB" = [yY] && "$(cat /proc/cpuinfo | grep -o 'sse4_2' | uniq)" = 'sse4_2' && "$CHECK_PCLMUL" = 'enabled' ]]; then
    ZLIBCUSTOM_DIR="zlib-cloudflare-${CLOUDFLARE_ZLIBVER}"
    ZLIBCUSTOM_OPT=" --with-zlib=../zlib-cloudflare-${CLOUDFLARE_ZLIBVER}"
    # if using cloudflare zlib libary set the default gzip compression level higher instead of 5 set to 9 
    # defaults  benchmarks show performance is still very high even with level 9 with cloudflare zlib library
    # https://community.centminmod.com/posts/64167/
    if [[ "$CLOUDFLARE_ZLIBRAUTOMAX" = [yY] && -f /usr/local/nginx/conf/nginx.conf ]]; then
      sed -i 's|gzip_comp_level .*|gzip_comp_level 9;|' /usr/local/nginx/conf/nginx.conf
    else
      if [[ -f /usr/local/nginx/conf/nginx.conf && "$(grep 'gzip_comp_level 9' /usr/local/nginx/conf/nginx.conf)" ]]; then
        sed -i 's|gzip_comp_level .*|gzip_comp_level 5;|' /usr/local/nginx/conf/nginx.conf
      fi
    fi
    if [[ "$CLOUDFLARE_ZLIBRAUTOMAX" = [yY] && -f /usr/local/src/centminmod/config/nginx/nginx.conf ]]; then
      sed -i 's|gzip_comp_level .*|gzip_comp_level 9;|' /usr/local/src/centminmod/config/nginx/nginx.conf
    else
      if [[ -f /usr/local/src/centminmod/config/nginx/nginx.conf && "$(grep 'gzip_comp_level 9' /usr/local/src/centminmod/config/nginx/nginx.conf)" ]]; then
        sed -i 's|gzip_comp_level .*|gzip_comp_level 5;|' /usr/local/src/centminmod/config/nginx/nginx.conf
      fi
    fi
    if [[ "$CLOUDFLARE_ZLIB" = [yY] && "$CLOUDFLARE_ZLIB_DYNAMIC" = [yY] ]]; then
      ZLIBCF_RPATH='/usr/local/zlib-cf/lib:'
      ZLIBCF_OPT='-L/usr/local/zlib-cf/lib '
      ZLIBCFINC_OPT='-I/usr/local/zlib-cf/include '
      ZLIBCUSTOM_OPT=" --with-zlib=../zlib-cloudflare-${CLOUDFLARE_ZLIBVER}"
    fi
    # disable clang compiler and switch to gcc compiler due to clang 3.4.2 errors when enabling
    # cloudflare zlib
    if [[ "$CLANG" = [yY] && "$CENTOS_EIGHT" -eq '8' ]]; then
      if [[ "$CLANG" = [yY] || "$CLANG_FOUR" = [yY] || "$CLANG_FIVE" = [yY] || "$CLANG_SIX" = [yY] || "$CLANG_SEVEN" = [yY] || "$CLANG_EIGHT" = [yY] ]] && [ -f /usr/bin/clang ]; then
        CLANG='y'
      fi
    elif [[ "$CLANG" = [yY] && "$CENTOS_SEVEN" -eq '7' ]]; then
      CLANG='y'
      if [[ "$CLANG_MASTER" = [yY] && -f /opt/sbin/llvm-release_master/bin/clang ]]; then
        CLANG_FOUR='n'
        CLANG_FIVE='n'
        CLANG_SIX='n'
        CLANG_MASTER='y'
      elif [[ "$CLANG_EIGHT" = [yY] && -f /opt/sbin/llvm-release_80/bin/clang ]]; then
        CLANG_FOUR='n'
        CLANG_FIVE='n'
        CLANG_SIX='n'
        CLANG_SEVEN='n'
        CLANG_EIGHT='y'
        CLANG_MASTER='n'
      elif [[ "$CLANG_SEVEN" = [yY] && -f /opt/rh/llvm-toolset-7.0/root/usr/bin/clang ]]; then
        CLANG_FOUR='n'
        CLANG_FIVE='n'
        CLANG_SIX='n'
        CLANG_SEVEN='y'
        CLANG_EIGHT='n'
        CLANG_MASTER='n'
      elif [[ "$CLANG_SEVEN" = [yY] && -f /opt/sbin/llvm-release_70/bin/clang ]]; then
        CLANG_FOUR='n'
        CLANG_FIVE='n'
        CLANG_SIX='n'
        CLANG_SEVEN='y'
        CLANG_EIGHT='n'
        CLANG_MASTER='n'
      elif [[ "$CLANG_SIX" = [yY] && -f /opt/sbin/llvm-release_60/bin/clang ]]; then
        CLANG_FOUR='n'
        CLANG_FIVE='n'
        CLANG_SIX='y'
        CLANG_MASTER='n'
      elif [[ "$CLANG_FIVE" = [yY] && -f /opt/sbin/llvm-release_50/bin/clang ]]; then
        CLANG_FOUR='n'
        CLANG_FIVE='y'
        CLANG_SIX='n'
        CLANG_MASTER='n'
      else
        CLANG_FOUR='y'
        CLANG_FIVE='n'
        CLANG_SIX='n'
        CLANG_MASTER='n'
      fi
    elif [[ "$CLANG" = [yY] && "$CENTOS_SIX" -eq '6' ]]; then
      CLANG='n'
      DEVTOOLSETNINE='y'
      DEVTOOLSETEIGHT='n'
      DEVTOOLSETSEVEN='n'
    elif [[ "$CLANG" = [nN] && "$CENTOS_SIX" -eq '6' ]]; then
      CLANG='n'
      DEVTOOLSETNINE='y'
      DEVTOOLSETEIGHT='n'
      DEVTOOLSETSEVEN='n'
    fi
  fi

  if [[ "$CLOUDFLARE_ZLIBRESET" = [yY] && "$CLOUDFLARE_ZLIB" != [yY] ]]; then
    # if not using Cloudflare zlib library and you previously set gzip compression level to 9, reset it back to level 5
    if [[ -f /usr/local/nginx/conf/nginx.conf && "$(grep 'gzip_comp_level 9' /usr/local/nginx/conf/nginx.conf)" ]]; then
      sed -i 's|gzip_comp_level .*|gzip_comp_level 5;|' /usr/local/nginx/conf/nginx.conf
    fi
    if [[ -f /usr/local/src/centminmod/config/nginx/nginx.conf && "$(grep 'gzip_comp_level 9' /usr/local/src/centminmod/config/nginx/nginx.conf)" ]]; then
      sed -i 's|gzip_comp_level .*|gzip_comp_level 5;|' /usr/local/src/centminmod/config/nginx/nginx.conf
    fi
  fi

  echo
  echo "before routine NGINX_OPENRESTY=$NGINX_OPENRESTY"
  echo
  if [[ "$NGINX_OPENRESTY" = [yY] ]]; then
    MEMCDIR=$(tar -tzf "$DIR_TMP/${NGX_MEMCLINKFILE}" | head -1 | cut -f1 -d"/")
    SRCACHEDIR=$(tar -tzf "$DIR_TMP/${NGX_SRCACHELINKFILE}" | head -1 | cut -f1 -d"/")
    SETMISCDIR=$(tar -tzf "$DIR_TMP/${NGX_SETMISCLINKFILE}" | head -1 | cut -f1 -d"/")
    DEVELKITDIR=$(tar -tzf "$DIR_TMP/${NGX_DEVELKITLINKFILE}" | head -1 | cut -f1 -d"/")
    ECHODIR=$(tar -tzf "$DIR_TMP/${NGX_ECHOLINKFILE}" | head -1 | cut -f1 -d"/")
    REDISDIR=$(tar -tzf "$DIR_TMP/${NGX_REDISLINKFILE}" | head -1 | cut -f1 -d"/")
    ngxopenresty_patch

    # nginx 1.9.11+ dynamic module support 
    # https://github.com/vision5/ngx_devel_kit#building-as-a-dynamic-module
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_DEVELKIT" = [yY] ]]; then
        # certain oprenresty modules need to be compiled as dynamic modules if ngx_devel_kit
        # module is compiled as a dynamic module
        NGXDYNAMIC_SETMISC='y'
        DEVELKITOPT=" --add-dynamic-module=../${DEVELKITDIR}"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ndk_http_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ndk_http_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ndk_http_module.so.old
      fi
    else
        DEVELKITOPT=" --add-module=../${DEVELKITDIR}"
      # if NGXDYNAMIC_DEVELKIT='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_DEVELKIT='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ndk_http_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ndk_http_module.so
      fi
      if [ -f /usr/local/nginx/modules/ndk_http_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ndk_http_module.so.old
      fi
    fi

    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/memc-nginx-module#installation
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_MEMC" = [yY] ]]; then
        MEMCOPT=" --add-dynamic-module=../${MEMCDIR}"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_memc_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_memc_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_memc_module.so.old
      fi
    else
        MEMCOPT=" --add-module=../${MEMCDIR}"
      # if NGXDYNAMIC_MEMC='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_MEMC='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_memc_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_memc_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_memc_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_memc_module.so.old
      fi
    fi

    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/srcache-nginx-module#installation
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_SRCCACHE" = [yY] ]]; then
        SRCCACHEOPT=" --add-dynamic-module=../${SRCACHEDIR}"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_srcache_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_srcache_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_srcache_filter_module.so.old
      fi
    else
        SRCCACHEOPT=" --add-module=../${SRCACHEDIR}"
      # if NGXDYNAMIC_SRCCACHE='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_SRCCACHE='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_srcache_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_srcache_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_srcache_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_srcache_filter_module.so.old
      fi
    fi

    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/set-misc-nginx-module#installation
      if [[ "$ORESTY_SETMISCGIT" = [yY] ]]; then
        pushd "$DIR_TMP"
        rm -rf set-misc-nginx-module-master
        time git clone -b master --depth=1 https://github.com/openresty/set-misc-nginx-module.git set-misc-nginx-module-master
        popd
      fi
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$ORESTY_SETMISC" = [yY] && "$NGXDYNAMIC_SETMISC" = [yY] ]]; then
      if [[ "$ORESTY_SETMISCGIT" = [yY] ]]; then
        SETMISCOPT=" --add-dynamic-module=../set-misc-nginx-module-master"
      else
        SETMISCOPT=" --add-dynamic-module=../${SETMISCDIR}"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_set_misc_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_set_misc_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_set_misc_module.so.old
      fi
    elif [[ "$ORESTY_SETMISC" = [yY] ]]; then
      if [[ "$ORESTY_SETMISCGIT" = [yY] ]]; then
        SETMISCOPT=" --add-module=../set-misc-nginx-module-master"
      else
        SETMISCOPT=" --add-module=../${SETMISCDIR}"
      fi
      # if NGXDYNAMIC_SETMISC='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_SETMISC='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_set_misc_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_set_misc_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_set_misc_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_set_misc_module.so.old
      fi
    fi

    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/echo-nginx-module#installation
      if [[ "$ORESTY_ECHOGIT" = [yY] ]]; then
        pushd "$DIR_TMP"
        rm -rf echo-nginx-module-master
        time git clone -b master --depth=1 https://github.com/openresty/echo-nginx-module.git echo-nginx-module-master
        popd
      fi
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_ECHO" = [yY] ]]; then
      echonginx_patch
      if [[ "$ORESTY_ECHOGIT" = [yY] ]]; then
        ECHOOPT=" --add-dynamic-module=../echo-nginx-module-master"
      else
        ECHOOPT=" --add-dynamic-module=../${ECHODIR}"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_echo_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_echo_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_echo_module.so.old
      fi
    else
      echonginx_patch
      if [[ "$ORESTY_ECHOGIT" = [yY] ]]; then
        ECHOOPT=" --add-module=../echo-nginx-module-master"
      else
        ECHOOPT=" --add-module=../${ECHODIR}"
      fi
      # if NGXDYNAMIC_ECHO='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_ECHO='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_echo_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_echo_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_echo_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_echo_module.so.old
      fi
    fi

    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/redis2-nginx-module#installation
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_REDISTWO" = [yY] ]]; then
        REDISOPT=" --add-dynamic-module=../${REDISDIR}"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_redis2_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_redis2_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_redis2_module.so.old
      fi
    else
        REDISOPT=" --add-module=../${REDISDIR}"
      # if NGXDYNAMIC_REDISTWO='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_REDISTWO='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_redis2_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_redis2_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_redis2_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_redis2_module.so.old
      fi
    fi
  else
    MEMCOPT=""
    SRCCACHEOPT=""
    SETMISCOPT=""
    DEVELKITOPT=""
    ECHOOPT=""
    REDISOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_set_misc_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_set_misc_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_set_misc_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_set_misc_module.so.old
      fi
      if [[ -f /usr/local/nginx/modules/ngx_http_echo_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_echo_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_echo_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_echo_module.so.old
      fi
  fi

  echo
  echo "before routine ORESTY_LUANGINX=$ORESTY_LUANGINX"
  echo
  if [[ "$ORESTY_LUANGINX" = [yY] ]]; then
    # auto enable openresty stream lua nginx module when ORESTY_LUANGIN='y' set
    NGX_LUASTREAM='y'
    NGXDYNAMIC_STREAM='n'
    # disable stream-lua-nginx module for nginx 1.17+ compatibility
    # https://community.centminmod.com/posts/74157/ can be override
    # via persistent config file variable NGX_LUASTREAM_FORCED='y'
    if [[ "$DETECT_NGXVER" -ge '1017000' && "$NGX_LUASTREAM_FORCED" != [yY] ]]; then
      NGX_LUASTREAM='n'
    fi
    # stream-lua-nginx-module requires nginx stream core (--with-stream)
    # and its source download via ORESTY_LUASTREAM='y'
    if [[ "$NGINX_STREAM" != [yY] || "$ORESTY_LUASTREAM" != [yY] ]]; then
      NGX_LUASTREAM='n'
    fi
    luanginx_patch
    # lua module AWS-LC compatibility fixes fail the build when they can't
    # be applied; the OpenResty nginx core patch set is all or nothing
    luanginx_module_fixes || { NGX_CONFIGURE_ERR=1; return 1; }
    openresty_nginx_patchset || { NGX_CONFIGURE_ERR=1; return 1; }
    # LUAJIT_XCFLAGOPT=" --with-luajit-xcflags='-DLUAJIT_NUMMODE=2'"
    LUAJIT_XCFLAGOPT=""
    # lua nginx 0.10.7 and lower not compatible with openssl 1.1.x branch
    # so fall back to 1.0.2 branch if lua nginx module is enabled
    OPENSSL_VERSION="$OPENSSL_VERSIONFALLBACK"
    export OPENSSL_VERSION="$OPENSSL_VERSIONFALLBACK"
    NGX_LUANGINXDIR=$(tar -tzf "$DIR_TMP/${NGX_LUANGINXLINKFILE}" | head -1 | cut -f1 -d"/")
    if [[ "$NGX_LUASTREAM" = [yY] ]]; then
      NGX_LUASTREAMDIR=$(tar -tzf "$DIR_TMP/${NGX_LUASTREAMLINKFILE}" | head -1 | cut -f1 -d"/")
    fi
    if [[ "$NGX_LUAUPSTREAM" = [yY] ]]; then
      NGX_LUAUPSTREAMDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAUPSTREAMLINKFILE}" | head -1 | cut -f1 -d"/")
    fi
    if [[ "$NGX_LUAUPSTREAMCACHE" = [yY] ]]; then
      NGX_LUAUPSTREAMCACHEDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAUPSTREAMCACHELINKFILE}" | head -1 | cut -f1 -d"/")
    fi
    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/echo-nginx-module#installation
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_LUA" = [yY] ]]; then
      # luapatch
      # lua-upstream uses lua-nginx symbols, so it has to be a dynamic module
      # loaded after ngx_http_lua_module.so, stream-lua is self contained
      LUAOPT=" --add-dynamic-module=../$NGX_LUANGINXDIR"
      if [[ "$NGX_LUAUPSTREAM" = [yY] ]]; then
        LUAOPT="$LUAOPT --add-dynamic-module=../$NGX_LUAUPSTREAMDIR"
      fi
      if [[ "$NGX_LUASTREAM" = [yY] ]]; then
        LUAOPT="$LUAOPT --add-module=../$NGX_LUASTREAMDIR"
      fi
      if [[ "$NGX_LUAUPSTREAMCACHE" = [yY] ]]; then
        # no dynamic module support upstream, it only links into a static lua-nginx
        echo "skipping lua-upstream-cache-nginx-module, it requires NGXDYNAMIC_LUA='n'"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_lua_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
        if [[ "$NGX_LUAUPSTREAM" = [yY] ]]; then
          echo "load_module \"modules/ngx_http_lua_upstream_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
        fi
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_lua_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_lua_module.so.old
      fi
    else
      LUAOPT=" --add-module=../$NGX_LUANGINXDIR"
      if [[ "$NGX_LUAUPSTREAM" = [yY] ]]; then
        LUAOPT="$LUAOPT --add-module=../$NGX_LUAUPSTREAMDIR"
      fi
      if [[ "$NGX_LUASTREAM" = [yY] ]]; then
        LUAOPT="$LUAOPT --add-module=../$NGX_LUASTREAMDIR"
      fi
      if [[ "$NGX_LUAUPSTREAMCACHE" = [yY] ]]; then
        LUAOPT="$LUAOPT --add-module=../$NGX_LUAUPSTREAMCACHEDIR"
      fi
      # if NGXDYNAMIC_LUA='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_LUA='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_lua_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_lua_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_lua_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_lua_module.so.old
      fi
    fi

    export LUAJIT_LIB='/usr/local/nginx-dep/lib'
    export LUAJIT_INC="/usr/local/nginx-dep/include/luajit-2.1"

    LUALD_OPT="-Wl,-rpath,${QUICTLS_RPATH}${PCRE_TWO_RPATH}${ZLIBCF_RPATH}${BORINGSSL_RPATH}${AWS_LC_RPATH}${LIBRESSL_RPATH}/usr/local/nginx-dep/lib"
    if [[ ! -f /usr/bin/lua || ! -f /usr/include/lua.h ]]; then
      time $YUMDNFBIN -q -y install lua lua-devel${DISABLEREPO_DNF}
    fi

      if [[ "$(uname -m)" = 'x86_64' ]]; then
          LUALIB_DIR='lib64'
      else
          LUALIB_DIR='lib'
      fi

      NGX_LUAMEMCACHEDDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAMEMCACHEDLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUAMYSQLDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAMYSQLLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUAREDISDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAREDISLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUADNSDIR=$(tar -tzf "$DIR_TMP/${NGX_LUADNSLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUAUPLOADDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAUPLOADLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUAWEBSOCKETDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAWEBSOCKETLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUALOCKDIR=$(tar -tzf "$DIR_TMP/${NGX_LUALOCKLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUASTRINGDIR=$(tar -tzf "$DIR_TMP/${NGX_LUASTRINGLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUAREDISPARSERDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAREDISPARSERLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUAUPSTREAMCHECKDIR=$(tar -tzf "$DIR_TMP/${NGX_LUAUPSTREAMCHECKLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUALRUCACHEDIR=$(tar -tzf "$DIR_TMP/${NGX_LUALRUCACHELINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUARESTYCOREDIR=$(tar -tzf "$DIR_TMP/${NGX_LUARESTYCORELINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUALOGGERSOCKETDIR=$(tar -tzf "$DIR_TMP/${NGX_LUALOGGERSOCKETLINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUACOOKIEDIR=$(tar -tzf "$DIR_TMP/${NGX_LUACOOKIELINKFILE}" | head -1 | cut -f1 -d"/")
      NGX_LUACJSONDIR=$(tar -tzf "$DIR_TMP/${NGX_LUACJSONLINKFILE}" | head -1 | cut -f1 -d"/")  
      BUILDLUA_VER=5.1
      cd "${DIR_TMP}/$NGX_LUAMEMCACHEDDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      cd "${DIR_TMP}/$NGX_LUAMYSQLDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      cd "${DIR_TMP}/$NGX_LUAREDISDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      cd "${DIR_TMP}/$NGX_LUADNSDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      cd "${DIR_TMP}/$NGX_LUAUPLOADDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      cd "${DIR_TMP}/$NGX_LUAWEBSOCKETDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      cd "${DIR_TMP}/$NGX_LUALOCKDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      cd "${DIR_TMP}/$NGX_LUASTRINGDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      # C modules must build against the LuaJIT headers, not the system lua-devel 5.3/5.4 ones
      cd "${DIR_TMP}/$NGX_LUAREDISPARSERDIR"; make clean; make LUA_INCLUDE_DIR="$LUAJIT_INC"; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep' LUA_INCLUDE_DIR="$LUAJIT_INC"
      cd "${DIR_TMP}/$NGX_LUAUPSTREAMCHECKDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep';
      # install as resty/logger/socket.lua so require "resty.logger.socket" resolves
      cd "${DIR_TMP}/$NGX_LUALOGGERSOCKETDIR"; chmod +x lib/resty/logger/*; mkdir -p /usr/local/nginx-dep/lib/lua/${BUILDLUA_VER}/resty/logger; \cp -rpf lib/resty/logger/* /usr/local/nginx-dep/lib/lua/${BUILDLUA_VER}/resty/logger/
      # copy directly, older lua-resty-cookie master snapshots have no Makefile
      cd "${DIR_TMP}/$NGX_LUACOOKIEDIR"; \cp -rpf lib/resty/*.lua /usr/local/nginx-dep/lib/lua/${BUILDLUA_VER}/resty/
      cd "${DIR_TMP}/$NGX_LUACJSONDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep' LUA_INCLUDE_DIR="$LUAJIT_INC"
      cd "${DIR_TMP}/$NGX_LUALRUCACHEDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      cd "${DIR_TMP}/$NGX_LUARESTYCOREDIR"; make clean; LUA_VERSION="$BUILDLUA_VER" make install PREFIX='/usr/local/nginx-dep'
      # optional ORESTY_LUA* extras (lua-resty-limit-traffic, lua-resty-http,
      # lua-resty-openssl, nginx-lua-prometheus, lua-resty-ja4), default off
      luaresty_extras_install
      echo
      echo "ls -lahR /usr/local/nginx-dep/lib/lua/${BUILDLUA_VER}/resty/"
      ls -lahR /usr/local/nginx-dep/lib/lua/${BUILDLUA_VER}/resty/
      echo
      echo "setup lua_package_path include file"
      echo "lua_package_path '/usr/local/nginx-dep/lib/lua/?.lua;/usr/local/nginx-dep/lib/lua/5.1/?.lua;/usr/local/nginx-dep/lib/lua/5.1/?/init.lua;/usr/local/nginx-dep/lib/lua/ngx/?.lua;/usr/local/nginx-dep/lib/lua/resty/?.lua;;';" > /usr/local/nginx/conf/lua-package-path-include.conf

      # initial installs: nginx_install.inc adds this include after copying nginx.conf
      if [ -f /usr/local/nginx/conf/nginx.conf ]; then
        LUAPACKAGEPATH_INCLUDECHECK=$(grep '/usr/local/nginx/conf/lua-package-path-include.conf' /usr/local/nginx/conf/nginx.conf)
        if [[ -z "$LUAPACKAGEPATH_INCLUDECHECK" ]]; then
          sed -i 's|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;|\/usr\/local\/nginx\/conf\/fastcgi_param_https_map.conf;\ninclude \/usr\/local\/nginx\/conf\/lua-package-path-include.conf;|g' /usr/local/nginx/conf/nginx.conf
          #service nginx restart >/dev/null 2>&1
        fi
      fi
      echo
      cd "${DIR_TMP}"
  else
    LUAOPT=""
    LUALD_OPT="-Wl,-rpath,${QUICTLS_RPATH}${PCRE_TWO_RPATH}${ZLIBCF_RPATH}${BORINGSSL_RPATH}${AWS_LC_RPATH}${LIBRESSL_RPATH}/usr/local/nginx-dep/lib"
    if [[ "$ORESTY_LUALIMITTRAFFIC" = [yY] || "$ORESTY_LUAHTTP" = [yY] || "$ORESTY_LUAOPENSSL" = [yY] || "$ORESTY_LUAPROMETHEUS" = [yY] || "$ORESTY_LUAJA4" = [yY] ]]; then
      cecho "ORESTY_LUA* optional Lua libraries skipped: they need ORESTY_LUANGINX='y'" $boldyellow
    fi
    if [[ -f /usr/local/nginx/modules/ngx_http_lua_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
      rm -rf /usr/local/nginx/modules/ngx_http_lua_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_lua_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_lua_module.so.old
    fi
    echo > /usr/local/nginx/conf/lua-package-path-include.conf
  fi

  if [[ "$NGINX_SPDY" = [yY] ]]; then
    if [[ "$NGINX_SPDYPATCHED" = [yY] ]]; then
      SPDYOPT=""
    else
      SPDYOPT=" --with-http_spdy_module"
    fi
  else
    SPDYOPT=""
  fi

  if [[ "$NGINX_RTMP_HTTPFLV" = [yY] && -n "$NGX_RTMP_HTTPFLVDIR" ]]; then
    # nginx-http-flv-module replaces arut nginx-rtmp-module, never both
    RTMPOPT=" --add-module=../${NGX_RTMP_HTTPFLVDIR}"
  elif [[ "$NGINX_RTMP" = [yY] && "$NGINX_RTMP_HTTPFLV" != [yY] ]]; then
    RTMPOPT=" --add-module=../nginx-rtmp-module"
  else
    RTMPOPT=""
  fi    

  if [[ "$NGINX_FLV" = [yY] ]]; then
    FLVOPT=" --with-http_flv_module"
  else
    FLVOPT=""
  fi  

  if [[ "$NGINX_MP4" = [yY] ]]; then
    MPOPT=" --with-http_mp4_module"
  else
    MPOPT=""
  fi  

  echo
  echo "before routine NGINX_SECURELINK=$NGINX_SECURELINK"
  echo
  if [[ "$NGINX_SECURELINK" = [yY] ]]; then
    SECURELINKOPT=" --with-http_secure_link_module"
  else
    SECURELINKOPT=""
  fi

  echo
  echo "before routine NGINX_FANCYINDEX=$NGINX_FANCYINDEX"
  echo
  if [[ "$NGINX_FANCYINDEX" = [yY] ]]; then
    NGX_FANCYINDEXDIR=$(tar -tzf "$DIR_TMP/${NGX_FANCYINDEXLINKFILE}" | head -1 | cut -f1 -d"/")
    if [[ -z "$NGX_FANCYINDEXDIR" || "$NGX_FANCYINDEXDIR" = '.' || "$NGX_FANCYINDEXDIR" = '..' || ! -f "$DIR_TMP/$NGX_FANCYINDEXDIR/config" ]]; then
      cecho "Error: NGINX_FANCYINDEX='y' but ${NGX_FANCYINDEXLINKFILE} is missing or corrupt" $boldyellow
      NGX_CONFIGURE_ERR=1
      return 1
    fi
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_FANCYINDEX" = [yY] ]]; then
      FANCYINDEXOPT=" --add-dynamic-module=../$NGX_FANCYINDEXDIR"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_fancyindex_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old
      fi
    else
      FANCYINDEXOPT=" --add-module=../$NGX_FANCYINDEXDIR"
      # if NGXDYNAMIC_FANCYINDEX='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_fancyindex_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_FANCYINDEX='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old
      fi
    fi
  else
    FANCYINDEXOPT=""
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old
      fi
  fi

  if [[ "$NGINX_VHOSTSTATS" = [yY] ]]; then
    if [ ! -f /var/log/nginx/vts.db ]; then
      touch /var/log/nginx/vts.db
      chown nginx /var/log/nginx/vts.db
    fi
    if [ -f /usr/bin/git ]; then
      if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_VHOSTSTATS" = [yY] ]]; then
        VTSOPT=" --add-dynamic-module=../nginx-module-vts"
        if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
          echo "load_module \"modules/ngx_http_vhost_traffic_status_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
        fi
      else
        VTSOPT=" --add-module=../nginx-module-vts"
      fi
      if [[ ! -d "${DIR_TMP}/nginx-module-vts" ]]; then
      cd "$DIR_TMP"
      time git clone "$NGX_VTSLINK" nginx-module-vts
      # sed -i 's|color:       black;|color:       white;|g' "${DIR_TMP}/nginx-module-vts/share/status.template.html"
      sed -i 's|#DED|#43a6df|g' "${DIR_TMP}/nginx-module-vts/share/status.template.html"
      # sed -i 's|color:       black;|color:       white;|g' "${DIR_TMP}/nginx-module-vts/share/status.compress.html"
      sed -i 's|#DED|#43a6df|g' "${DIR_TMP}/nginx-module-vts/share/status.compress.html"
      cd nginx-module-vts/util
      ./tplToDefine.sh ../share/status.template.html > ../src/ngx_http_vhost_traffic_status_module_html.h
      # ./tplToDefine.sh ../share/status.compress.html > ../src/ngx_http_vhost_traffic_status_module_html.h
      cd ../
      # setup /vhost_status.html
      \cp -af "${DIR_TMP}/nginx-module-vts/share/status.compress.html" /usr/local/nginx/html/vhost_status.html
      if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
        MAINURIHOST=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Nginx Configure IP CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v3 | jq -r '.ip')
      elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
        MAINURIHOST=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Nginx Configure IP CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
      fi
      NEWURI="/vhost_status"
      if [ -f /usr/local/nginx/html/vhost_status.html ]; then
          sed -i "s|{{uri}}|$NEWURI|" /usr/local/nginx/html/vhost_status.html
          if [[ ! "$(grep '<option value=60>60</option>' /usr/local/nginx/html/vhost_status.html)" ]]; then
            sed -i 's|<option value=8>8</option>|<option value=8>8</option><option value=15>15</option><option value=60>60</option>|' /usr/local/nginx/html/vhost_status.html
          fi
        fi
      elif [[ -d "${DIR_TMP}/nginx-module-vts" && -d "${DIR_TMP}/nginx-module-vts/.git" ]]; then
        rm -rf "${DIR_TMP}/nginx-module-vts"
        cd "$DIR_TMP"
        time git clone "$NGX_VTSLINK" nginx-module-vts
        # sed -i 's|color:       black;|color:       white;|g' "${DIR_TMP}/nginx-module-vts/share/status.template.html"
        sed -i 's|#DED|#43a6df|g' "${DIR_TMP}/nginx-module-vts/share/status.template.html"
        # sed -i 's|color:       black;|color:       white;|g' "${DIR_TMP}/nginx-module-vts/share/status.compress.html"
        sed -i 's|#DED|#43a6df|g' "${DIR_TMP}/nginx-module-vts/share/status.compress.html"
        cd nginx-module-vts/util
        ./tplToDefine.sh ../share/status.template.html > ../src/ngx_http_vhost_traffic_status_module_html.h
        # ./tplToDefine.sh ../share/status.compress.html > ../src/ngx_http_vhost_traffic_status_module_html.h
        cd ../
        # setup /vhost_status.html
        \cp -af "${DIR_TMP}/nginx-module-vts/share/status.compress.html" /usr/local/nginx/html/vhost_status.html
        if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
          MAINURIHOST=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Nginx Configure IP CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v3 | jq -r '.ip')
        elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
          MAINURIHOST=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Nginx Configure IP CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.ip')
        fi
        NEWURI="/vhost_status"
        if [ -f /usr/local/nginx/html/vhost_status.html ]; then
          sed -i "s|{{uri}}|$NEWURI|" /usr/local/nginx/html/vhost_status.html
          if [[ ! "$(grep '<option value=60>60</option>' /usr/local/nginx/html/vhost_status.html)" ]]; then
            sed -i 's|<option value=8>8</option>|<option value=8>8</option><option value=15>15</option><option value=60>60</option>|' /usr/local/nginx/html/vhost_status.html
          fi
        fi
      fi
    else
      VTSOPT=""
    fi
  else
    VTSOPT=""
  fi

  echo
  echo "before routine NGINX_STICKY=$NGINX_STICKY"
  echo
  if [[ "$NGINX_STICKY" = [yY] ]]; then
    if [[ "$NGINX_STICKYVER" = 'master' ]]; then
      NGX_STICKYDIR='nginx-sticky-module-master'
    else
      NGX_STICKYDIR=$(tar -tzf "$DIR_TMP/${NGX_STICKYLINKFILE}" | head -1 | cut -f1 -d"/")
    fi
    nginx_sticky_api_fix
    nginx_sticky_native_switch
    STICKYOPT=" --add-module=../$NGX_STICKYDIR${NGX_STICKY_NATIVEOPT}"
  else
    STICKYOPT=""
  fi

  echo
  echo "before routine NGINX_UPSTREAMCHECK=$NGINX_UPSTREAMCHECK"
  echo
  if [[ "$NGINX_UPSTREAMCHECK" = [yY] ]]; then
    NGX_UPSTREAMCHECKDIR=$(tar -tzf "$DIR_TMP/${NGX_UPSTREAMCHECKLINKFILE}" | head -1 | cut -f1 -d"/")
    UPSTREAMOPT=" --add-module=../$NGX_UPSTREAMCHECKDIR"
  else
    UPSTREAMOPT=""
  fi

    NGXVER_BRANCH=$(echo $NGINX_VERSION | cut -d . -f1,2 | sed -e 's|\.|00|g')
    ngver_branch=$(echo $ngver | cut -d . -f1,2 | sed -e 's|\.|00|g')
    if [[ "$NGXVER_BRANCH" -ge '10023' ]] || [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        NGINX_PAGESPEED='n'
        NGXDYNAMIC_NGXPAGESPEED='n'
    fi
    if [[ "$ngver_branch" -ge '10023' ]] || [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        NGINX_PAGESPEED='n'
        NGXDYNAMIC_NGXPAGESPEED='n'
    fi

  if [[ "$NGINX_PAGESPEED" = [yY] && "$(uname -m)" = 'x86_64' ]]; then
    # ngxpagespeed_patched
    ngxpagespeed_setpipepatch
    
    # only need to invoke ngxpagespeedinstall at this stage if it is nginx upgrade
    # no need for it to be invoked at initial first time centmin mod install as
    # inc/nginx_install.inc has it's own call to this function when variable
    # NGINX_PAGESPEED=y
    if [[ "$ngver" ]]; then
      ngxpagespeedinstall
    fi
    NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDLINKFILE}" | head -1 | cut -f1 -d"/")
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_NGXPAGESPEED" = [yY] ]]; then
      if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
          PGSPEEDOPT=" --add-dynamic-module=../$NGXPGSPEED_DIR"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_pagespeed.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_pagespeed.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so.old
      fi
    elif [[ "$DYNAMIC_SUPPORT" = [yY] ]]; then
        # ngxpagespeed_patched
      if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
          PGSPEEDOPT=" --add-module=../$NGXPGSPEED_DIR"
      fi
      # if NGXDYNAMIC_NGXPAGESPEED='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_NGXPAGESPEED='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_pagespeed.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_pagespeed.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so.old
      fi
    else
      if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
          PGSPEEDOPT=" --add-module=../$NGXPGSPEED_DIR"
      fi
      # if NGXDYNAMIC_NGXPAGESPEED='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_NGXPAGESPEED='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_pagespeed.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_pagespeed.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so.old
      fi
    fi
  else
    PGSPEEDOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_pagespeed.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_pagespeed.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so.old
      fi
  fi

  echo
  echo "before routine NGINX_LIBATOMIC=$NGINX_LIBATOMIC"
  echo
  if [[ "$NGINX_LIBATOMIC" = [yY] ]]; then
    if [ ! -f "/usr/${LIBDIR}/libatomic_ops.a" ]; then
     echo "/usr/${LIBDIR}/libatomic_ops.a not found"
     echo "installing libatomic_ops-devel"
      yum${CACHESKIP} -q -y install libatomic_ops-devel
    else
     echo "/usr/${LIBDIR}/libatomic_ops.a found"
    fi
    if [[ "$CENTOS_SEVEN" = '7' && "$(uname -m)" = 'x86_64' && "$(rpm -qa centmin-libatomic_ops | grep -o "centmin-libatomic_ops-${NGINX_LIBATOMIC_VERSION}")" != "centmin-libatomic_ops-${NGINX_LIBATOMIC_VERSION}" ]]; then
      echo "installing newer libatomic_ops library ${NGINX_LIBATOMIC_VERSION}"
      # PREFIX=/usr/local version
      # wget${ipv_forceopt_wget} -q "${LOCALCENTMINMOD_MIRROR}/centminmodparts/libatomic_ops/centmin-libatomic_ops-${NGINX_LIBATOMIC_VERSION}-1.el7.x86_64.rpm" -O "${DIR_TMP}/centmin-libatomic_ops-${NGINX_LIBATOMIC_VERSION}-1.el7.x86_64.rpm"
      # PREFIX=/usr/local/nginx-dep version
      wget${ipv_forceopt_wget} -q "${LOCALCENTMINMOD_MIRROR}/centminmodparts/libatomic_ops/nginx-dep/centmin-libatomic_ops-${NGINX_LIBATOMIC_VERSION}-1.el7.x86_64.rpm" -O "${DIR_TMP}/centmin-libatomic_ops-${NGINX_LIBATOMIC_VERSION}-1.el7.x86_64.rpm"
      echo "yum -y localinstall ${DIR_TMP}/centmin-libatomic_ops-${NGINX_LIBATOMIC_VERSION}-1.el7.x86_64.rpm"
      yum -y localinstall "${DIR_TMP}/centmin-libatomic_ops-${NGINX_LIBATOMIC_VERSION}-1.el7.x86_64.rpm"
      ldconfig
    fi
    if [ -f /usr/local/nginx-dep/lib/libatomic_ops.a ]; then
      ldconfig
      LIBATOMICOPT=" --with-libatomic"
    else
      LIBATOMICOPT=" --with-libatomic"
    fi
    LIBATOMIC_NGX_OPTS=' -Wno-pointer-sign '
  else
    LIBATOMICOPT=""
    LIBATOMIC_NGX_OPTS=""
  fi

  echo
  echo "before routine NGINX_PCREJIT=$NGINX_PCREJIT"
  echo
  if [[ "$NGINX_PCREJIT" = [yY] ]]; then
    if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] ]]; then
      PCRELINKDIR=$(tar -tzf "$DIR_TMP/${PCRETWOLINKFILE}" | head -1 | cut -f1 -d"/")
    else
      PCRELINKDIR=$(tar -tzf "$DIR_TMP/${PCRELINKFILE}" | head -1 | cut -f1 -d"/")
    fi
    echo "NGINX_PCREJIT=$NGINX_PCREJIT"
    echo "PCRELINKDIR=$PCRELINKDIR"
    if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && "$NGINX_PCRE_DYNAMIC" = [yY] && -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre2-8.so)" ]]; then
      PCREJITOPT=" --with-pcre-jit"
      PCRE_TWO_RPATH='/usr/local/nginx-dep/lib:'
      LIBBROTLIENC_OPT="-L/usr/local/nginx-dep/lib ${PCRE_TWO_LD} "
      LIBBROTLIINC_OPT='-I/usr/local/nginx-dep/include '
    elif [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && "$NGINX_PCRE_DYNAMIC" = [yY] && ! -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre2-8.so)" ]]; then
      source_pcre_two_install || return $?
      PCREJITOPT=" --with-pcre-jit"
      PCRE_TWO_RPATH='/usr/local/nginx-dep/lib:'
      LIBBROTLIENC_OPT="-L/usr/local/nginx-dep/lib ${PCRE_TWO_LD} "
      LIBBROTLIINC_OPT='-I/usr/local/nginx-dep/include '
    elif [[ "$NGINX_PCRE_DYNAMIC" = [yY] && -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre.so)" ]]; then
      PCREJITOPT=" --with-pcre-jit"
      LIBBROTLIENC_OPT='-L/usr/local/nginx-dep/lib '
      LIBBROTLIINC_OPT='-I/usr/local/nginx-dep/include '
    elif [[ "$NGINX_PCRE_DYNAMIC" = [yY] && ! -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre.so)" ]]; then
      nginx_pcreinstall || return $?
      PCREJITOPT=" --with-pcre-jit"
      LIBBROTLIENC_OPT='-L/usr/local/nginx-dep/lib '
      LIBBROTLIINC_OPT='-I/usr/local/nginx-dep/include '
    else
      PCREJITOPT=" --with-pcre=../$PCRELINKDIR --with-pcre-jit"
    fi
  else
    PCREJITOPT=""
  fi

  if [[ "$NGINX_WEBDAV" = [yY] ]]; then
    NGX_WEBDAVLINKDIR=$(tar -tzf "$DIR_TMP/${NGX_WEBDAVLINKFILE}" | head -1 | cut -f1 -d"/")
    nginx_webdav_deps || { NGX_CONFIGURE_ERR=1; return 1; }

    WEBDAVOPT=" --with-http_dav_module --add-module=../$NGX_WEBDAVLINKDIR"
  else
    WEBDAVOPT=""
  fi

else

  if [[ "$NGINX_DEBUG" = [yY] ]]; then
    NGINX_DEBUGOPT=' --with-debug'
    STRIPNGINX=n
  else
    NGINX_DEBUGOPT=""
  fi  

  if [[ "$NGINX_HTTP2" = [yY] ]]; then  
    # only apply Nginx HTTP/2 if Nginx version is >= 1.9.3 and <1.9.5 OR >= 1.9.5
    if [[ "$DETECT_NGXVER" -ge '1009003' && "$DETECT_NGXVER" -lt '1009005' ]] || [[ "$DETECT_NGXVER" -ge '1009005' ]] || [[ "$NGX_VEREVAL" = 'master' ]] || [[ "$NGX_VEREVAL" = 'quic' ]] || [[ "$NGX_VEREVAL" = 'master-google' ]]; then
      if [[ "$NGINX_SPDYPATCHED" = [yY] ]]; then
        NGINX_SPDY=y
        HTTPTWOOPT=' --with-http_spdy_module --with-http_v2_module'
      else
        NGINX_SPDY=n
        if [[ "$ngver" = 'quic' ]] || [[ "$NGINX_QUIC_SUPPORT" = [yY] && "$DETECT_NGXVER" -ge '1025000' ]] || [[ "$AWS_LC_SWITCH" = [yY] && "$DETECT_NGXVER" -ge '1027000' ]]; then
          if [[ "$NGINX_QUIC_DEBUG" = [yY] ]]; then
            HTTPTWOOPT=' --with-debug --with-http_v2_module --with-http_v3_module'
            NGINX_DEBUG_QUIC_OPT=' -DNGX_QUIC_DEBUG_PACKETS -DNGX_QUIC_DEBUG_FRAMES -DNGX_QUIC_DEBUG_CRYPTO '
            # HTTPTWOOPT=' --with-http_v3_module'
          else
            HTTPTWOOPT=' --with-http_v2_module --with-http_v3_module'
            NGINX_DEBUG_QUIC_OPT=""
          fi
        else
          HTTPTWOOPT=' --with-http_v2_module'
        fi
      fi
    fi
  else
    echo "no NGINX_HTTP2='y' #2"
    HTTPTWOOPT=""
    if [[ "$DETECT_NGXVER" -lt '1009003' ]]; then
      NGINX_SPDY=y
    fi
  fi

  if [[ "$NGINX_STUBSTATUS" = [yY] ]]; then
    STUBSTATUSOPT=" --with-http_stub_status_module"
  else
    STUBSTATUSOPT=""
  fi  

  if [[ "$NGINX_SUB" = [yY] ]]; then
    SUBOPT=" --with-http_sub_module"
  else
    SUBOPT=""
  fi  

  if [[ "$NGINX_ADDITION" = [yY] ]]; then
    ADDITIONOPT=" --with-http_addition_module"
  else
    ADDITIONOPT=""
  fi  

  if [[ "$NGINX_IMAGEFILTER" = [yY] ]]; then
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_IMAGEFILTER" = [yY] ]]; then
      IMAGEFILTEROPT=" --with-http_image_filter_module=dynamic"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_image_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so.old
      fi
    else
      IMAGEFILTEROPT=" --with-http_image_filter_module"
      # if NGXDYNAMIC_IMAGEFILTER='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_IMAGEFILTER='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so.old
      fi
    fi
  else
    IMAGEFILTEROPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_image_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_image_filter_module.so.old
      fi
  fi

  if [[ "$NGINX_XSLT" = [yY] ]]; then
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_XSLT" = [yY] ]]; then
      NGXXSLTOPT=" --with-http_xslt_module=dynamic"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_xslt_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_xslt_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_module.so.old
      fi
    else
      NGXXSLTOPT=" --with-http_xslt_module"
      # if NGXDYNAMIC_XSLT='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_XSLT='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_xslt_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_xslt_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_module.so.old
      fi
    fi
  else
    NGXXSLTOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_xslt_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_xslt_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_xslt_module.so.old
      fi
  fi

  if [[ "$NGINX_PERL" = [yY] ]]; then
    if [ ! -f /usr/share/perl5/ExtUtils/Embed.pm ]; then
      time $YUMDNFBIN -q -y install perl-ExtUtils-Embed${DISABLEREPO_DNF}
    fi
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_PERL" = [yY] ]]; then
      NGXPERLOPT=" --with-http_perl_module=dynamic"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_perl_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_perl_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so.old
      fi
    else
      NGXPERLOPT=" --with-http_perl_module"
      # if NGXDYNAMIC_PERL='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_PERL='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_perl_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_perl_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so.old
      fi
    fi
  else
    NGXPERLOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_perl_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_perl_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_perl_module.so.old
      fi
  fi

  if [[ "$NGINX_CACHEPURGE" = [yY] ]]; then
    NGX_CACHEPURGEDIR=$(tar -tzf "$DIR_TMP/${NGX_CACHEPURGEFILE}" | head -1 | cut -f1 -d"/")
    ngx_cachepurge_freenginx_fix
    CACHEPURGEOPT=" --add-module=../$NGX_CACHEPURGEDIR"
  else
    CACHEPURGEOPT=""
  fi

  if [[ "$NGINX_ACCESSKEY" = [yY] ]]; then
    ACCESSKEYOPT=" --add-module=../nginx-accesskey-2.0.3"
  else
    ACCESSKEYOPT=""
  fi    

  if [[ "$NGINX_HTTPCONCAT" = [yY] ]]; then
    NGX_CONCATDIR=$(tar -tzf "$DIR_TMP/${NGX_CONCATLINKFILE}" | head -1 | cut -f1 -d"/")
    HTTPCONCATOPT=" --add-module=../$NGX_CONCATDIR"
  else
    HTTPCONCATOPT=""
  fi

  if [[ "$ORESTY_HEADERSMORE" = [yY] ]]; then
    NGX_HEADERSMOREDIR=$(tar -tzf "$DIR_TMP/${NGX_HEADERSMORELINKFILE}" | head -1 | cut -f1 -d"/")
    # gitmaster option
    if [[ "$ORESTY_HEADERSMOREGIT" = [yY] ]]; then
      pushd "$DIR_TMP"
      rm -rf headers-more-nginx-module-master
      time git clone -b master --depth=1 https://github.com/openresty/headers-more-nginx-module.git headers-more-nginx-module-master
      popd
    fi
    # nginx 1.9.11+ dynamic module support 
    # https://github.com/openresty/headers-more-nginx-module#installation
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_HEADERSMORE" = [yY] ]]; then
      if [[ "$ORESTY_HEADERSMOREGIT" = [yY] ]]; then
        HEADERSMOREOPT=" --add-dynamic-module=../headers-more-nginx-module-master"
      else
        HEADERSMOREOPT=" --add-dynamic-module=../$NGX_HEADERSMOREDIR"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_headers_more_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old
      fi
    else
      if [[ "$ORESTY_HEADERSMOREGIT" = [yY] ]]; then
        HEADERSMOREOPT=" --add-module=../headers-more-nginx-module-master"
      else
        HEADERSMOREOPT=" --add-module=../$NGX_HEADERSMOREDIR"
      fi
      # if NGXDYNAMIC_HEADERSMORE='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_HEADERSMORE='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old
      fi
    fi
  else
    HEADERSMOREOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_headers_more_filter_module.so.old
      fi
  fi

  if [[ "$NGINX_HTTPREDIS" = [yY] ]]; then
    NGX_HTTPREDISDIR=$(tar -tzf "$DIR_TMP/${NGX_HTTPREDISLINKFILE}" | head -1 | cut -f1 -d"/")
    HTTPREDISOPT=" --add-module=../$NGX_HTTPREDISDIR"
  else
    HTTPREDISOPT=""
  fi

  if [[ "$NGINX_AUTHREQ" = [yY] ]]; then
    AUTHREQOPT=' --with-http_auth_request_module'
  else
    AUTHREQOPT=""
  fi

  # ngx_http_json_module (json_set) arrived in nginx 1.31.5 and is static only.
  # Angie and freenginx have no such module and their configure rejects the switch
  if [[ "$NGINX_JSON" = [yY] && "$ngver" != 'angie' && "$FREENGINX_INSTALL" != [yY] && "$DETECT_NGXVER" -ge '1031005' ]]; then
    HTTP_JSONOPT=' --with-http_json_module'
  else
    HTTP_JSONOPT=""
  fi
  angie_acme_switch

  if [[ "$LIBRESSL_SWITCH" = [yY] ]]; then
    LIBRESSLDIR=$(tar -tzf "$DIR_TMP/${LIBRESSL_LINKFILE}" 2>&1 | head -1 | cut -f1 -d"/" | grep libressl)
    LIBRESSLOPT=" --with-openssl=../$LIBRESSLDIR"
    OPENSSLOPT=""
    LRT='-lrt '
  else
    if [ "$NOSOURCEOPENSSL" == 'n' ]; then
      OPENSSLDIR=$(tar -tzf "$DIR_TMP/${OPENSSL_LINKFILE}" | head -1 | cut -f1 -d"/")
      LIBRESSLOPT=""
      if [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" != [yY] ]] || [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" = [yY] ]]; then
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          OPENSSLOPT=" --with-openssl=../openssl-tls1.3"
          TLSTHREEOPT='y'
        else
          OPENSSLOPT=" --with-openssl=../openssl-tls1.3"
          OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
        fi
      elif [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$ORESTY_LUANGINX" != [yY] ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$ORESTY_LUANGINX" = [yY] ]]; then
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          TLSTHREEOPT='y'
        else
          OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
        fi
      else
        if [[ "$TLSONETHREE_DETECT" = [yY] ]]; then
          if [[ "$(uname -m)" = 'x86_64' ]]; then
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
            TLSTHREEOPT='y'
          else
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
            OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
          fi
        else
          if [[ "$(uname -m)" = 'x86_64' ]]; then
            if [[ "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
              OPENSSLOPT=" --with-openssl=../$OPENSSLDIR --with-openssl-opt='enable-ec_nistp_64_gcc_128'"
            else
              OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
            fi
          else
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          fi
        fi
      fi
      LRT=""
    else
      OPENSSLDIR=$(tar -tzf "$DIR_TMP/${OPENSSL_LINKFILE}" | head -1 | cut -f1 -d"/")
      # export OPENSSL_BPATH=$DIR_TMP
      LIBRESSLOPT=""
      if [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" != [yY] ]] || [[ "$TLSONETHREE" = [yY] && "$ORESTY_LUANGINX" = [yY] ]]; then
        OPENSSL_CUSTOMPATH='/opt/openssl-tls1.3'
        export STATICLIBSSL="${OPENSSL_CUSTOMPATH}"
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          OPENSSLOPT=" --with-openssl=../openssl-tls1.3"
          TLSTHREEOPT='y'
        else
          OPENSSLOPT=" --with-openssl=../openssl-tls1.3"
          OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
        fi
      elif [[ "$OPENSSL_SYSTEM_USE" = [yY] ]]; then
        echo "2 NOSOURCEOPENSSL=y + OPENSSL_SYSTEM_USE=y"
        OPENSSLOPT=""
        if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
          if [[ ! -d /usr/lib64/openssl11 || ! -d /usr/include/openssl11 ]]; then
            yum -y install openssl11 openssl11-devel openssl11-static openssl11-libs
          fi
          CC_OPENSSL11_OPT=' -I/usr/include/openssl11 '
          LD_OPENSSL11_OPT='-L/usr/lib64/openssl11 -lssl '
        fi
      elif [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$ORESTY_LUANGINX" != [yY] ]] || [[ "$DETECTOPENSSL_ONEONE" = '1.1.1' && "$ORESTY_LUANGINX" = [yY] ]]; then
        if [[ "$(uname -m)" = 'x86_64' ]]; then
          OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          TLSTHREEOPT='y'
        else
          OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
        fi
      else
        export STATICLIBSSL="${OPENSSL_CUSTOMPATH}"
        if [[ "$TLSONETHREE_DETECT" = [yY] ]]; then
          if [[ "$(uname -m)" = 'x86_64' ]]; then
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
            TLSTHREEOPT='y'
          else
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
            OPENSSLOPT_B=" --with-openssl-opt=enable-tls1_3"
          fi
          echo "line 2625 OPENSSLOPT=$OPENSSLOPT"
        else
          if [[ "$(uname -m)" = 'x86_64' ]]; then
            if [[ "$ECNISTP_CHECK" && ! -d "${DIR_TMP}/${OPENSSL_QUIC_DIR}" ]]; then
              OPENSSLOPT=" --with-openssl=../$OPENSSLDIR --with-openssl-opt='enable-ec_nistp_64_gcc_128'"
            else
              OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
            fi
          else
            OPENSSLOPT=" --with-openssl=../$OPENSSLDIR"
          fi
          echo "line 2636 OPENSSLOPT=$OPENSSLOPT"
        fi
      fi
      LRT=""
    fi
  fi

  if [[ "$NGINX_SPDY" = [yY] ]]; then
    if [[ "$NGINX_SPDYPATCHED" = [yY] ]]; then
      SPDYOPT=""
    else
      SPDYOPT=" --with-http_spdy_module"
    fi
  else
    SPDYOPT=""
  fi

  if [[ "$NGINX_RTMP_HTTPFLV" = [yY] && -n "$NGX_RTMP_HTTPFLVDIR" ]]; then
    # nginx-http-flv-module replaces arut nginx-rtmp-module, never both
    RTMPOPT=" --add-module=../${NGX_RTMP_HTTPFLVDIR}"
  elif [[ "$NGINX_RTMP" = [yY] && "$NGINX_RTMP_HTTPFLV" != [yY] ]]; then
    RTMPOPT=" --add-module=../nginx-rtmp-module"
  else
    RTMPOPT=""
  fi    

  if [[ "$NGINX_FLV" = [yY] ]]; then
    FLVOPT=" --with-http_flv_module"
  else
    FLVOPT=""
  fi    

  if [[ "$NGINX_MP4" = [yY] ]]; then
    MPOPT=" --with-http_mp4_module"
  else
    MPOPT=""
  fi    

  if [[ "$NGINX_SECURELINK" = [yY] ]]; then
    SECURELINKOPT=" --with-http_secure_link_module"
  else
    SECURELINKOPT=""
  fi  

  if [[ "$NGINX_FANCYINDEX" = [yY] ]]; then
    NGX_FANCYINDEXDIR=$(tar -tzf "$DIR_TMP/${NGX_FANCYINDEXLINKFILE}" | head -1 | cut -f1 -d"/")
    if [[ -z "$NGX_FANCYINDEXDIR" || "$NGX_FANCYINDEXDIR" = '.' || "$NGX_FANCYINDEXDIR" = '..' || ! -f "$DIR_TMP/$NGX_FANCYINDEXDIR/config" ]]; then
      cecho "Error: NGINX_FANCYINDEX='y' but ${NGX_FANCYINDEXLINKFILE} is missing or corrupt" $boldyellow
      NGX_CONFIGURE_ERR=1
      return 1
    fi
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_FANCYINDEX" = [yY] ]]; then
      FANCYINDEXOPT=" --add-dynamic-module=../$NGX_FANCYINDEXDIR"
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_fancyindex_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old
      fi
    else
      FANCYINDEXOPT=" --add-module=../$NGX_FANCYINDEXDIR"
      # if NGXDYNAMIC_FANCYINDEX='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_fancyindex_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_FANCYINDEX='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old
      fi
    fi
  else
    FANCYINDEXOPT=""
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_fancyindex_module.so.old
      fi
  fi

  if [[ "$NGINX_STICKY" = [yY] ]]; then
    NGX_STICKYDIR=$(tar -tzf "$DIR_TMP/${NGX_STICKYLINKFILE}" | head -1 | cut -f1 -d"/")
    nginx_sticky_api_fix
    nginx_sticky_native_switch
    STICKYOPT=" --add-module=../$NGX_STICKYDIR${NGX_STICKY_NATIVEOPT}"
  else
    STICKYOPT=""
  fi

  if [[ "$NGINX_UPSTREAMCHECK" = [yY] ]]; then
    NGX_UPSTREAMCHECKDIR=$(tar -tzf "$DIR_TMP/${NGX_UPSTREAMCHECKLINKFILE}" | head -1 | cut -f1 -d"/")
    UPSTREAMOPT=" --add-module=../$NGX_UPSTREAMCHECKDIR"
  else
    UPSTREAMOPT=""
  fi

  if [[ "$NGINX_PAGESPEED" = [yY] ]]; then
    # ngxpagespeed_patched
    ngxpagespeed_setpipepatch
    
    # only need to invoke ngxpagespeedinstall at this stage if it is nginx upgrade
    # no need for it to be invoked at initial first time centmin mod install as
    # inc/nginx_install.inc has it's own call to this function when variable
    # NGINX_PAGESPEED=y
    if [[ "$ngver" ]]; then
      ngxpagespeedinstall
    fi
    NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDLINKFILE}" | head -1 | cut -f1 -d"/")
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_NGXPAGESPEED" = [yY] ]]; then
      if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
          PGSPEEDOPT=" --add-dynamic-module=../$NGXPGSPEED_DIR"
      fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_pagespeed.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_pagespeed.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so.old
      fi
    elif [[ "$DYNAMIC_SUPPORT" = [yY] ]]; then
        # ngxpagespeed_patched
      if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
          PGSPEEDOPT=" --add-module=../$NGXPGSPEED_DIR"
      fi
      # if NGXDYNAMIC_NGXPAGESPEED='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_NGXPAGESPEED='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_pagespeed.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_pagespeed.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so.old
      fi
    else
      if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
          PGSPEEDOPT=" --add-module=../$NGXPGSPEED_DIR"
      fi
      # if NGXDYNAMIC_NGXPAGESPEED='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_NGXPAGESPEED='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_pagespeed.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_pagespeed.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so.old
      fi
    fi
  else
    PGSPEEDOPT=""
      if [[ -f /usr/local/nginx/modules/ngx_pagespeed.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_pagespeed.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_pagespeed.so.old
      fi
  fi

  if [[ "$NGINX_LIBATOMIC" = [yY] ]]; then
    LIBATOMICOPT=""
  else
    LIBATOMICOPT=""
  fi

  if [[ "$NGINX_PCREJIT" = [yY] ]]; then
    PCREJITOPT=""
  else
    PCREJITOPT=""
  fi

  if [[ "$NGINX_WEBDAV" = [yY] ]]; then
    NGX_WEBDAVLINKDIR=$(tar -tzf "$DIR_TMP/${NGX_WEBDAVLINKFILE}" | head -1 | cut -f1 -d"/")
    nginx_webdav_deps || { NGX_CONFIGURE_ERR=1; return 1; }

    WEBDAVOPT=" --with-http_dav_module --add-module=../$NGX_WEBDAVLINKDIR"
  else
    WEBDAVOPT=""
  fi

fi

if [[ "$NGINX_PASSENGER" = [yY] && "$RUBY_VERSION" ]]; then
  export PATH=/usr/local/rvm/gems/${RUBY_VERSION}/bin:/usr/local/rvm/rubies/${RUBY_VERSION}/bin:$PATH
  PASSENGERS_PATH=$(/bin/find /usr/local/rvm/gems -name 'passenger-config' | grep bin | tail -1)
  echo
  echo "RUBY_VERSION"
  echo "$RUBY_VERSION"
  echo
  echo "passenger-config --nginx-addon-dir"
  passenger-config --nginx-addon-dir
  # sleep 10
fi

if [[ "$NGINX_PASSENGER" = [yY] && -d "$(passenger-config --nginx-addon-dir)" ]]; then
  # [[ -s "/etc/profile.d/rvm.sh" ]] && source "/etc/profile.d/rvm.sh"  # This loads RVM into a shell session.
  if [ -f /usr/local/nginx/conf/passenger.conf ]; then
    sed -i 's/#passenger_/passenger_/g' /usr/local/nginx/conf/passenger.conf
  fi
  RUBYMODULE=" --add-module=$(passenger-config --nginx-addon-dir)"
  echo
  echo "RUBY_VERSION"
  echo $RUBY_VERSION
  echo
  echo "RUBYMODULE"
  echo $RUBYMODULE
  echo
  # /usr/bin/env
  # echo
else
  RUBYMODULE=""
fi

# disable Clang compiler for Nginx if NGINX_PASSENGER=y as Clang fails
# to compile Passenger Nginx Module while GCC compiler works
if [[ "$NGINX_PASSENGER" = [yY] ]]; then
  CLANG='n'
fi

# ngx_pagespeed => 1.10 switch back to GCC instead of Clang compiler
# https://community.centminmod.com/posts/22882/
if [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f1)" -ge '1' ]] && [[ "$(echo $NGXPGSPEED_VER | cut -d . -f2)" -ge '10' ]] && [[ "$NGINX_PAGESPEED" = [yY] ]] && [[ "$CENTOS_SIX" = '6' ]]; then
  CLANG='n'
elif [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f1)" -ge '1' ]] && [[ "$(echo $NGXPGSPEED_VER | cut -d . -f2)" -ge '10' ]] && [[ "$NGINX_PAGESPEED" = [yY] ]] && [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
  CLANG='n'
elif [[ "$NGINX_PAGESPEED" = [yY] ]]; then
  CLANG='n'
fi

if [[ "$NGINX_LIBBROTLI" = [yY] && "$(uname -m)" = 'x86_64' ]]; then
  #libbroti_install
  { 
  ngxbrotli_download
  } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_brotli.log"
  [[ "${PIPESTATUS[*]}" = "0 0" ]] || { NGX_CONFIGURE_ERR=1; return 1; }
  # initial installs don't have nginx directories setup from inc/brotli.inc routines yet
  # so need to do it at the stage of initial first time nginx installs
  if [[ "$INITIALINSTALL" = [yY] && ! -f /usr/local/nginx/conf/brotli_inc.conf ]]; then
cat > "/usr/local/nginx/conf/brotli_inc.conf" <<EIF
brotli on;
brotli_static on;
brotli_min_length 1400;
brotli_buffers 1024 8k;
brotli_comp_level 5;
brotli_types text/plain text/css text/xml application/javascript application/x-javascript application/xml application/xml+rss application/ecmascript application/json image/svg+xml;
EIF
    # nginx_install.inc adds the brotli include after copying nginx.conf
    if [ -f /usr/local/nginx/conf/nginx.conf ]; then
      BROTLI_INCLUDECHECK=$(grep '/usr/local/nginx/conf/brotli_inc.conf' /usr/local/nginx/conf/nginx.conf)
      if [[ -z "$BROTLI_INCLUDECHECK" && -f /usr/local/nginx/conf/brotli_inc.conf ]]; then
            sed -i 's/http {/http { \n include \/usr\/local\/nginx\/conf\/brotli_inc.conf;/g' /usr/local/nginx/conf/nginx.conf
      fi
      sed -i 's|^ #include \/usr\/local\/nginx\/conf\/brotli_inc.conf;| include \/usr\/local\/nginx\/conf\/brotli_inc.conf;|g' /usr/local/nginx/conf/nginx.conf
    fi
  fi
  if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_BROTLI" = [yY] ]]; then
    BROTLIOPT=' --add-dynamic-module=../ngx_brotli'
    if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre2-8.so)" ]]; then
      PCRE_TWO_RPATH='/usr/local/nginx-dep/lib:'
      LIBBROTLIENC_OPT="-L/usr/local/nginx-dep/lib ${PCRE_TWO_LD} "
      LIBBROTLIINC_OPT='-I/usr/local/nginx-dep/include '
    else
      LIBBROTLIENC_OPT='-L/usr/local/nginx-dep/lib '
      LIBBROTLIINC_OPT='-I/usr/local/nginx-dep/include '
    fi
    if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
      echo "load_module \"modules/ngx_http_brotli_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      echo "load_module \"modules/ngx_http_brotli_static_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_filter_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_filter_module.so.old
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_static_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_static_module.so.old
    fi
  else
    BROTLIOPT=' --add-module=../ngx_brotli'
    if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre2-8.so)" ]]; then
      LIBBROTLIENC_OPT="-L/usr/local/nginx-dep/lib ${PCRE_TWO_LD} "
      LIBBROTLIINC_OPT='-I/usr/local/nginx-dep/include '
    else
      LIBBROTLIENC_OPT='-L/usr/local/nginx-dep/lib '
      LIBBROTLIINC_OPT='-I/usr/local/nginx-dep/include '
    fi
    # if NGXDYNAMIC_BROTLI='y' was previously set with nginx 1.9.11+, then the nginx
    # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
    # created
    # however, it seems if you then later recompile nginx with NGXDYNAMIC_BROTLI='y'
    # the old dynamic module would still be left in nginx dynamic modules directory
    # this is a check for that old dynamic module and if it exists, remove it
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_filter_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_filter_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_static_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_static_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_filter_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_filter_module.so.old
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_static_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_static_module.so.old
    fi
  fi
  if [[ "$NGINX_LIBBROTLISTATIC" = [yY] ]]; then
    export NGX_BROTLI_STATIC_MODULE_ONLY=1
  fi
  if [ -f /usr/local/nginx/conf/nginx.conf ]; then
    sed -i 's|^ #include \/usr\/local\/nginx\/conf\/brotli_inc.conf;| include \/usr\/local\/nginx\/conf\/brotli_inc.conf;|g' /usr/local/nginx/conf/nginx.conf
  fi
else
  BROTLIOPT=""
  # disable include file if exists
  if [ -f /usr/local/nginx/conf/nginx.conf ]; then
    sed -i 's|^ include \/usr\/local\/nginx\/conf\/brotli_inc.conf;| #include \/usr\/local\/nginx\/conf\/brotli_inc.conf;|g' /usr/local/nginx/conf/nginx.conf
  fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_filter_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_filter_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_static_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_static_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_filter_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_filter_module.so.old
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_brotli_static_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_brotli_static_module.so.old
    fi
fi

if [[ "$NGINX_ZSTD" = [yY] ]]; then
  {
  nginx_zstd_setup || exit $?
  echo "pre-check: DYNAMIC_SUPPORT=$DYNAMIC_SUPPORT"
  echo "pre-check: NGXDYNAMIC_ZSTD=$NGXDYNAMIC_ZSTD"
  if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_ZSTD" = [yY] ]]; then
    ZSTD_NGINX_OPT=' --add-dynamic-module=../zstd-nginx-module'
    ZSTD_NGINX_LIB_OPT="-L/usr/local/nginx-dep/lib "
    ZSTD_NGINX_INC_OPT='-I/usr/local/nginx-dep/include '
    # export ZSTD_LIB='/usr/local/nginx-dep/lib'
    # export ZSTD_INC="/usr/local/nginx-dep/include"
    echo "NGINX_ZSTD: NGINX_ZSTD=$NGINX_ZSTD"
    echo "DYNAMIC_SUPPORT=$DYNAMIC_SUPPORT"
    echo "NGXDYNAMIC_ZSTD=$NGXDYNAMIC_ZSTD"
    echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
    echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
    if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
      echo "load_module \"modules/ngx_http_zstd_filter_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      echo "load_module \"modules/ngx_http_zstd_static_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_zstd_filter_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_zstd_filter_module.so.old
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_zstd_static_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_zstd_static_module.so.old
    fi
  else
    ZSTD_NGINX_OPT=' --add-module=../zstd-nginx-module'
    ZSTD_NGINX_LIB_OPT="-L/usr/local/nginx-dep/lib "
    ZSTD_NGINX_INC_OPT='-I/usr/local/nginx-dep/include '
    # export ZSTD_LIB='/usr/local/nginx-dep/lib'
    # export ZSTD_INC="/usr/local/nginx-dep/include"
    echo "NGINX_ZSTD: NGINX_ZSTD=$NGINX_ZSTD"
    echo "DYNAMIC_SUPPORT=$DYNAMIC_SUPPORT"
    echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
    echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
  fi
  } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_zstd.log"
  [[ ${PIPESTATUS[0]} -eq 0 ]] || { NGX_CONFIGURE_ERR=1; return 1; }
else
  {
  ZSTD_NGINX_OPT=""
  echo "NGINX_ZSTD: NGINX_ZSTD=$NGINX_ZSTD"
  echo "DYNAMIC_SUPPORT=$DYNAMIC_SUPPORT"
  echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
  echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
  nginx_zstd_setup || exit $?
  } 2>&1 | tee "${CENTMINLOGDIR}/centminmod_${SCRIPT_VERSION}_${DT}_nginx_zstd.log"
  [[ ${PIPESTATUS[0]} -eq 0 ]] || { NGX_CONFIGURE_ERR=1; return 1; }
fi
if [[ "$NGINX_ZSTD" = [yY] ]]; then
  if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_ZSTD" = [yY] && -f /usr/local/nginx/modules/ngx_http_zstd_filter_module.so ]]; then
    ZSTD_NGINX_OPT=' --add-dynamic-module=../zstd-nginx-module'
    # export ZSTD_LIB='/usr/local/nginx-dep/lib'
    # export ZSTD_INC="/usr/local/nginx-dep/include"
  else
    ZSTD_NGINX_OPT=' --add-module=../zstd-nginx-module'
    # export ZSTD_LIB='/usr/local/nginx-dep/lib'
    # export ZSTD_INC="/usr/local/nginx-dep/include"
  fi
else
  ZSTD_NGINX_OPT=""
fi

if [[ "$FREENGINX_INSTALL" = [yY] ]] && [[ -d "${DIR_TMP}/freenginx-${NGINX_VERSION}" && ! "$ngver" ]]; then
  cd "${DIR_TMP}/freenginx-${NGINX_VERSION}"
elif [[ -d "${DIR_TMP}/nginx-${NGINX_VERSION}" && ! "$ngver" ]]; then
  cd "${DIR_TMP}/nginx-${NGINX_VERSION}"
fi

if [[ -d "${DIR_TMP}/nginx-${ngver}" && "$ngver" ]]; then
  cd "${DIR_TMP}/nginx-${ngver}"
fi

if [[ "$FREENGINX_INSTALL" = [yY] ]] && [[ -d "${DIR_TMP}/freenginx-${ngver}" && "$ngver" ]]; then
  cd "${DIR_TMP}/freenginx-${ngver}"
fi

if [ -f src/http/ngx_http_header_filter_module.c ]; then
  if [[ "$CUSTOMSERVERNAME" == [yY] ]]; then
    echo ""
    echo "Check existing server string:"
  grep "Server: " src/http/ngx_http_header_filter_module.c | grep -v full_string
    echo ""
    echo "Change server string to $CUSTOMSERVERSTRING"
  sed -i "s/Server: nginx/Server: $CUSTOMSERVERSTRING/g" src/http/ngx_http_header_filter_module.c
    echo ""
  fi
fi

if [[ -f src/core/ngx_log.h && "$NGINX_MAXERRBYTELIMIT" -ne '2048' && ! -z "$NGINX_MAXERRBYTELIMIT" ]]; then
  sed -i "s|^#define NGX_MAX_ERROR_STR.*|#define NGX_MAX_ERROR_STR   $NGINX_MAXERRBYTELIMIT|" src/core/ngx_log.h
  echo "NGX_MAX_ERROR_STR value"
  grep -w 'NGX_MAX_ERROR_STR' src/core/ngx_log.h
  echo
else
  echo "NGX_MAX_ERROR_STR value"
  grep -w 'NGX_MAX_ERROR_STR' src/core/ngx_log.h
  echo
fi

if [ ! -f /usr/bin/jemalloc.sh ]; then
  time $YUMDNFBIN -y install jemalloc jemalloc-devel${DISABLEREPO_DNF}
  if [[ -f /usr/bin/jemalloc.sh && -d /usr/include/jemalloc ]]; then
    if [[ "$GPERFTOOLS_SOURCEINSTALL" = [yY] ]]; then
      JEMALLOC_LD=""
    else
      JEMALLOC_LD='-ljemalloc'
    fi
  fi
elif [[ -f /usr/bin/jemalloc.sh && -d /usr/include/jemalloc ]]; then
  if [[ "$GPERFTOOLS_SOURCEINSTALL" = [yY] ]]; then
    JEMALLOC_LD=""
  else
    JEMALLOC_LD='-ljemalloc'
  fi
fi

# for jemalloc alternative mimalloc
if [[ "$NGINX_MIMALLOC" = [yY] ]] && [[ ! -f /usr/local/nginx-dep/lib/libmimalloc.so ]]; then
  if [[ "$NGINX_MIMALLOC" = [yY] && "$CENTOS_EIGHT" -eq '8' ]]; then
    wget${ipv_forceopt_wget} ${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/mimalloc/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el8.x86_64.rpm -O ${DIR_TMP}/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el8.x86_64.rpm
    time $YUMDNFBIN -y install "${DIR_TMP}/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el8.x86_64.rpm"
  elif [[ "$NGINX_MIMALLOC" = [yY] && "$CENTOS_SEVEN" -eq '7' ]]; then
    wget${ipv_forceopt_wget} ${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/mimalloc/mimalloc-custom-${NGINX_MIMALLOC_VERSION_EL7}-1.el7.x86_64.rpm -O ${DIR_TMP}/mimalloc-custom-${NGINX_MIMALLOC_VERSION_EL7}-1.el7.x86_64.rpm
    time $YUMDNFBIN -y install "${DIR_TMP}/mimalloc-custom-${NGINX_MIMALLOC_VERSION_EL7}-1.el7.x86_64.rpm"
  elif [[ "$NGINX_MIMALLOC" = [yY] && "$CENTOS_NINE" -eq '9' ]]; then
    wget${ipv_forceopt_wget} ${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/mimalloc/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el9.x86_64.rpm -O ${DIR_TMP}/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el9.x86_64.rpm
    time $YUMDNFBIN -y install "${DIR_TMP}/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el9.x86_64.rpm"
  elif [[ "$NGINX_MIMALLOC" = [yY] && "$CENTOS_TEN" -eq '10' ]]; then
    wget${ipv_forceopt_wget} ${LOCALCENTMINMOD_MIRROR}/centminmodparts/rpms/mimalloc/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el10.x86_64.rpm -O ${DIR_TMP}/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el10.x86_64.rpm
    time $YUMDNFBIN -y install "${DIR_TMP}/mimalloc-custom-${NGINX_MIMALLOC_VERSION}-1.el10.x86_64.rpm"
  fi
  if [[ -f /usr/local/nginx-dep/lib/libmimalloc.so && -f /usr/local/nginx-dep/include/mimalloc.h ]]; then
    if [[ "$GPERFTOOLS_SOURCEINSTALL" = [yY] ]]; then
      MIMALLOC_LD=""
      JEMALLOC_LD=""
    else
      MIMALLOC_LD='-lmimalloc'
      JEMALLOC_LD=""
    fi
  fi
elif [[ "$NGINX_MIMALLOC" = [yY] ]] && [[ -f /usr/local/nginx-dep/lib/libmimalloc.so && -f /usr/local/nginx-dep/include/mimalloc.h ]]; then
  if [[ "$GPERFTOOLS_SOURCEINSTALL" = [yY] ]]; then
    MIMALLOC_LD=""
    JEMALLOC_LD=""
  else
    MIMALLOC_LD='-lmimalloc'
    JEMALLOC_LD=""
  fi
fi

if [[ -f /usr/local/nginx-dep/bin/pcretest ]] && [[ "$ORESTY_LUANGINX" = [yY] ]]; then
  if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && "$NGINX_PCRE_DYNAMIC" = [yY] && -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre2-8.so)" ]]; then
    PCRE_LD=""
  else
    PCRE_LD=' -lpcre'
  fi
elif [[ ! -f /usr/local/nginx-dep/bin/pcretest ]] && [[ "$ORESTY_LUANGINX" = [yY] ]]; then
  nginx_pcreinstall || return $?
  if [[ "$DETECT_NGXVER" -ge '1021005' && "$NGINX_PCRE_TWO" = [yY] && "$NGINX_PCRE_DYNAMIC" = [yY] && -s "$(readlink -f /usr/local/nginx-dep/lib/libpcre2-8.so)" ]]; then
    PCRE_LD=""
  else
    PCRE_LD=' -lpcre'
  fi
else
  PCRE_LD=""
fi

# NGINX 1.9 stream support & 1.8 threads
# http://nginx.org/en/docs/stream/ngx_stream_core_module.html
NGXINSTALL_VER=$(echo "$NGINX_VERSION" | cut -d . -f1,2)
NGXUPGRADE_VER=$(echo "$ngver" | cut -d . -f1,2)
# ngver 'angie' has no version number for NGXUPGRADE_VER to match: without
# this Angie builds get no --with-stream or --with-stream_ssl_module
if [[ "$ngver" = 'angie' ]] || { [[ "$ngver" ]] && ngx_version_modern "$NGXUPGRADE_VER"; }; then
# if [[ "$ngver" && "$NGXUPGRADE_VER" > '1.9' ]]; then
  if [[ "$NGINX_STREAM" = [yY] ]]; then
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_STREAM" = [yY] ]]; then
      STREAM=' --with-stream=dynamic --with-stream_ssl_module'
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_stream_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_stream_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_module.so.old
      fi
    else
      STREAM=' --with-stream --with-stream_ssl_module'
      # if NGXDYNAMIC_STREAM='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_STREAM='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_stream_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_stream_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_module.so.old
      fi
    fi
  else
    STREAM=""
    if [ -f /usr/local/nginx/modules/ngx_stream_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_stream_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_module.so.old
    fi
  fi
  THREADS=' --with-threads'
  if [[ -f /usr/local/nginx/conf/nginx.conf && -f /usr/local/nginx/conf/redisupstream.conf ]]; then
    sed -i "s|^#include \/usr\/local\/nginx\/conf\/redisupstream.conf|include \/usr\/local\/nginx\/conf\/redisupstream.conf|" /usr/local/nginx/conf/nginx.conf
  fi
  # reuseport in virtual.conf: remove it when the running kernel rejects SO_REUSEPORT
  # (nginx would not start), re-add it to the default listen 80 line on EL7+ when the
  # kernel accepts it (keeping the backlog value and any other listen options), and
  # leave it alone when the kernel could not be tested
  if [[ -f /usr/local/nginx/conf/conf.d/virtual.conf ]]; then
    ngx_kernel_reuseport
    ngx_reuseport_rc=$?
    if [[ "$ngx_reuseport_rc" -eq 3 ]]; then
      sed -i -E 's/[[:space:]]+reuseport([[:space:];])/\1/g' /usr/local/nginx/conf/conf.d/virtual.conf
    elif [[ "$ngx_reuseport_rc" -eq 0 && -z "$(grep ' reuseport' /usr/local/nginx/conf/conf.d/virtual.conf)" ]] && [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
      sed -i -E "/^[[:space:]]*listen[[:space:]]+80[[:space:]]+default_server/ s|(backlog=[0-9]+)|\1 reuseport|" /usr/local/nginx/conf/conf.d/virtual.conf
    fi
  fi
  # workaround for nginx 1.9 compatibility
  # sed -i.bak 's|ngx_http_set_connection_log|ngx_set_connection_log|g' ${DIR_TMP}/lua-nginx-module-${ORESTY_LUANGINXVER}/src/ngx_http_lua_initworkerby.c
  # sed -i.bak 's|ngx_http_set_connection_log|ngx_set_connection_log|g' ${DIR_TMP}/lua-nginx-module-${ORESTY_LUANGINXVER}/src/ngx_http_lua_timer.c
elif [[ -z "$ngver" ]] && ngx_version_modern "$NGXINSTALL_VER"; then
  if [[ "$NGINX_STREAM" = [yY] ]]; then
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_STREAM" = [yY] ]]; then
      STREAM=' --with-stream=dynamic --with-stream_ssl_module'
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_stream_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_stream_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_module.so.old
      fi
    else
      STREAM=' --with-stream --with-stream_ssl_module'
      # if NGXDYNAMIC_STREAM='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_STREAM='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_stream_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_stream_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_module.so.old
      fi
    fi
  else
    STREAM=""
      if [[ -f /usr/local/nginx/modules/ngx_stream_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_stream_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_module.so.old
      fi
  fi
  THREADS=' --with-threads'
  if [[ -f /usr/local/nginx/conf/nginx.conf && -f /usr/local/nginx/conf/redisupstream.conf ]]; then
    sed -i "s|^#include \/usr\/local\/nginx\/conf\/redisupstream.conf|include \/usr\/local\/nginx\/conf\/redisupstream.conf|" /usr/local/nginx/conf/nginx.conf
  fi
  # reuseport in virtual.conf: remove it when the running kernel rejects SO_REUSEPORT
  # (nginx would not start), re-add it to the default listen 80 line on EL7+ when the
  # kernel accepts it (keeping the backlog value and any other listen options), and
  # leave it alone when the kernel could not be tested
  if [[ -f /usr/local/nginx/conf/conf.d/virtual.conf ]]; then
    ngx_kernel_reuseport
    ngx_reuseport_rc=$?
    if [[ "$ngx_reuseport_rc" -eq 3 ]]; then
      sed -i -E 's/[[:space:]]+reuseport([[:space:];])/\1/g' /usr/local/nginx/conf/conf.d/virtual.conf
    elif [[ "$ngx_reuseport_rc" -eq 0 && -z "$(grep ' reuseport' /usr/local/nginx/conf/conf.d/virtual.conf)" ]] && [[ "$CENTOS_SEVEN" = '7' || "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]]; then
      sed -i -E "/^[[:space:]]*listen[[:space:]]+80[[:space:]]+default_server/ s|(backlog=[0-9]+)|\1 reuseport|" /usr/local/nginx/conf/conf.d/virtual.conf
    fi
  fi
  # workaround for nginx 1.9 compatibility
  # sed -i.bak 's|ngx_http_set_connection_log|ngx_set_connection_log|g' ${DIR_TMP}/lua-nginx-module-${ORESTY_LUANGINXVER}/src/ngx_http_lua_initworkerby.c
  # sed -i.bak 's|ngx_http_set_connection_log|ngx_set_connection_log|g' ${DIR_TMP}/lua-nginx-module-${ORESTY_LUANGINXVER}/src/ngx_http_lua_timer.c  
elif [[ "$ngver" && "$NGXUPGRADE_VER" = '1.8' ]]; then
  STREAM=""
  THREADS=' --with-threads'
  if [[ -f /usr/local/nginx/conf/nginx.conf && -f /usr/local/nginx/conf/redisupstream.conf ]]; then
    sed -i "s|^include \/usr\/local\/nginx\/conf\/redisupstream.conf|#include \/usr\/local\/nginx\/conf\/redisupstream.conf|" /usr/local/nginx/conf/nginx.conf
  fi
  if [[ -f /usr/local/nginx/conf/conf.d/virtual.conf && "$(grep ' reuseport' /usr/local/nginx/conf/conf.d/virtual.conf)" ]]; then
    sed -i "s| reuseport||" /usr/local/nginx/conf/conf.d/virtual.conf
  fi
elif [[ -z "$ngver" && "$NGXINSTALL_VER" = '1.8' ]]; then
  STREAM=""
  THREADS=' --with-threads'
  if [[ -f /usr/local/nginx/conf/nginx.conf && -f /usr/local/nginx/conf/redisupstream.conf ]]; then
    sed -i "s|^include \/usr\/local\/nginx\/conf\/redisupstream.conf|#include \/usr\/local\/nginx\/conf\/redisupstream.conf|" /usr/local/nginx/conf/nginx.conf
  fi
  if [[ -f /usr/local/nginx/conf/conf.d/virtual.conf && "$(grep ' reuseport' /usr/local/nginx/conf/conf.d/virtual.conf)" ]]; then
    sed -i "s| reuseport||" /usr/local/nginx/conf/conf.d/virtual.conf
  fi
else
  STREAM=""
  THREADS=""
  if [[ -f /usr/local/nginx/conf/nginx.conf && -f /usr/local/nginx/conf/redisupstream.conf ]]; then
    sed -i "s|^include \/usr\/local\/nginx\/conf\/redisupstream.conf|#include \/usr\/local\/nginx\/conf\/redisupstream.conf|" /usr/local/nginx/conf/nginx.conf
  fi
  if [[ -f /usr/local/nginx/conf/conf.d/virtual.conf && "$(grep ' reuseport' /usr/local/nginx/conf/conf.d/virtual.conf)" ]]; then
    sed -i "s| reuseport||" /usr/local/nginx/conf/conf.d/virtual.conf
  fi  
fi

if [[ "$NGINX_STREAMGEOIP" = [yY] ]]; then
  NGINX_GEOIP='y'
  #NGINX_GEOIPTWOLITE='y'
  NGX_STREAMGEOIPCHECK=$(grep 'STREAM_GEOIP=' "$NGINX_DIRINSTALL/auto/options")
  if [[ ! -d /usr/share/GeoIP ]]; then
    geoipinstall
  fi
  if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_STREAMGEOIP" = [yY] ]] && [ "$NGX_STREAMGEOIPCHECK" ]; then
    NGXDYNAMIC_GEOIP='y'
    STREAMGEOIPOPT=' --with-stream_geoip_module=dynamic'
    if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
      echo "load_module \"modules/ngx_stream_geoip_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
    fi
    if [ -f /usr/local/nginx/modules/ngx_stream_geoip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_geoip_module.so.old
    fi
  elif [ "$NGX_STREAMGEOIPCHECK" ]; then
    STREAMGEOIPOPT=' --with-stream_geoip_module'
    if [ -f /usr/local/nginx/modules/ngx_stream_geoip_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_geoip_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_stream_geoip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_geoip_module.so.old
    fi
  else
    STREAMGEOIPOPT=''
  fi
else
  STREAMGEOIPOPT=''
    if [ -f /usr/local/nginx/modules/ngx_stream_geoip_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_geoip_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_stream_geoip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_geoip_module.so.old
    fi
fi

if [[ "$NGINX_STREAMREALIP" = [yY] ]]; then
  NGINX_GEOIP='y'
  # NGINX_GEOIPTWOLITE='y'
  NGX_STREAMREALIPCHECK=$(grep 'STREAM_REALIP=' "$NGINX_DIRINSTALL/auto/options")
  if [[ ! -d /usr/share/GeoIP ]]; then
    geoipinstall
  fi
  if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_STREAMREALIP" = [yY] ]] && [ "$NGX_STREAMREALIPCHECK" ]; then
    NGXDYNAMIC_GEOIP='y'
    #STREAMREALIPOPT=' --with-stream_realip_module=dynamic'
    # dynamic module isn't supported yet
    STREAMREALIPOPT=' --with-stream_realip_module'
    if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
      # echo "load_module \"modules/ngx_stream_realip_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      echo "skip modules/ngx_stream_realip_module.so not supported yet"
    fi
    if [ -f /usr/local/nginx/modules/ngx_stream_realip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_realip_module.so.old
    fi
  elif [ "$NGX_STREAMREALIPCHECK" ]; then
    STREAMREALIPOPT=' --with-stream_realip_module'
    if [ -f /usr/local/nginx/modules/ngx_stream_realip_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_realip_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_stream_realip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_realip_module.so.old
    fi
  else
    STREAMREALIPOPT=''
  fi
else
  STREAMREALIPOPT=''
    if [ -f /usr/local/nginx/modules/ngx_stream_realip_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_realip_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_stream_realip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_stream_realip_module.so.old
    fi
fi

  if [[ "$NGINX_NJS" = [yY] ]]; then
    FLTO_OPT=""
    if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_NJS" = [yY] ]]; then
      NGINX_NJSOPT=' --add-dynamic-module=../njs/nginx'
      pushd "$DIR_TMP" || return 1
      rm -rf njs
      # njs 0.9.6+ auto/cc checks the whole quoted $CC with command -v, which rejects a
      # CC with a ccache prefix or compiler flags, so check only its first word
      git clone https://github.com/nginx/njs && (cd njs && git fetch --tags && git checkout "tags/$NGINX_NJS_VER" && sed -i 's|command -v "${CC}"|command -v "${CC%% *}"|' auto/cc) || { echo "error: could not get njs $NGINX_NJS_VER source"; popd; return 1; }
      popd
      # if [ ! -f /usr/bin/hg ]; then
      #   time $YUMDNFBIN -y install mercurial${DISABLEREPO_DNF}
      # fi
      # if [[ -f /usr/bin/hg && ! -d "${DIR_TMP}/njs" ]]; then
      #   pushd "$DIR_TMP"
      #   echo
      #   echo "hg clone https://hg.nginx.org/njs/"
      #   hg clone https://hg.nginx.org/njs/
      #   echo
      #   popd
      # elif [ -f /usr/bin/hg ]; then
      #   pushd "${DIR_TMP}/njs"
      #   hg pull
      #   popd
      # fi
      if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
        echo "load_module \"modules/ngx_http_js_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
        echo "load_module \"modules/ngx_stream_js_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_js_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_js_module.so.old
      fi
      if [ -f /usr/local/nginx/modules/ngx_stream_js_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_js_module.so.old
      fi
    else
      NGINX_NJSOPT=' --add-module=../njs/nginx'
      pushd "$DIR_TMP" || return 1
      rm -rf njs
      # njs 0.9.6+ auto/cc checks the whole quoted $CC with command -v, which rejects a
      # CC with a ccache prefix or compiler flags, so check only its first word
      git clone https://github.com/nginx/njs && (cd njs && git fetch --tags && git checkout "tags/$NGINX_NJS_VER" && sed -i 's|command -v "${CC}"|command -v "${CC%% *}"|' auto/cc) || { echo "error: could not get njs $NGINX_NJS_VER source"; popd; return 1; }
      popd
      # if [ ! -f /usr/bin/hg ]; then
      #   time $YUMDNFBIN -y install mercurial${DISABLEREPO_DNF}
      # fi
      # if [[ -f /usr/bin/hg && ! -d "${DIR_TMP}/njs" ]]; then
      #   pushd "$DIR_TMP"
      #   echo
      #   echo "hg clone https://hg.nginx.org/njs/"
      #   hg clone https://hg.nginx.org/njs/
      #   echo
      #   popd
      # elif [ -f /usr/bin/hg ]; then
      #   pushd "${DIR_TMP}/njs"
      #   hg pull
      #   popd
      # fi
      # if NGXDYNAMIC_NJS='y' was previously set with nginx 1.9.11+, then the nginx
      # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
      # created
      # however, it seems if you then later recompile nginx with NGXDYNAMIC_NJS='y'
      # the old dynamic module would still be left in nginx dynamic modules directory
      # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_http_js_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_js_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_js_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_js_module.so.old
      fi
        # this is a check for that old dynamic module and if it exists, remove it
      if [[ -f /usr/local/nginx/modules/ngx_stream_js_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_js_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_stream_js_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_js_module.so.old
      fi
    fi
  else
    NGINX_NJSOPT=""
    # CentOS 6 takes the CentOS 7 rules too: no LTO on initial installs, under 8 CPUs or
    # with 3650MB RAM or less. The else branch's unconditional -flto LTO-linked each of
    # the static OpenSSL's test programs and took about 48 minutes on a 2 CPU install.
    if [[ "$CENTOS_SIX" -eq '6' || "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
      FLTO_TOTALMEM=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
      FLTO_TOTALMEMMB=`echo "scale=0;$FLTO_TOTALMEM/1024" | bc`
      if [ -z "$FLTO_COMP_LEVEL" ]; then
        if [[ "$FLTO_TOTALMEMMB" -le '7950' ]]; then
          FLTO_COMP_LEVEL=1
        else
          FLTO_COMP_LEVEL=3
        fi
      fi
      if [[ "$FLTO_COMP" = [yY] && "$CLANG" = [yY] ]] && [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        FLTO_COMP_OPT=""
        if [ ! -f /usr/bin/ld.lld ]; then
          yum -y install lld
        fi
        if [[ "$CLANG_LTO_ENABLE" = [yY] ]]; then
          # default to Clang LTO Thin linker unless CLANG_LTO_FULL='y'
          if [[ "$CLANG_LTO_FULL" = [yY] ]]; then
            CLANG_FLTO_OPT=" -flto"
          else
            CLANG_FLTO_OPT=" -flto=thin"
          fi
          CLANG_FLTO_LDOPT="-fuse-ld=lld"
        else
          CLANG_FLTO_LDOPT="-fuse-ld=lld"
        fi
      elif [[ "$FLTO_COMP" = [yY] ]] && [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then
        FLTO_COMP_OPT=" -flto-compression-level=${FLTO_COMP_LEVEL}"
      else
        FLTO_COMP_OPT=""
      fi
      if [[ "$NGX_LDMOLD" = [yY] ]]; then
        # mold linker does not support LTO
        # https://github.com/rui314/mold
        if [[ "$FLTO_OPT_COUNT" ]]; then
          FLTO_OPT=" -flto=$FLTO_OPT_COUNT${FLTO_COMP_OPT}"
        else
          if [[ "$(nproc)" -ge '65' ]]; then
            FLTO_OPT=" -flto=12${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '49' && "$(nproc)" -le '64' ]]; then
            FLTO_OPT=" -flto=8${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '33' && "$(nproc)" -le '48' ]]; then
            FLTO_OPT=" -flto=6${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '25' && "$(nproc)" -le '32' ]]; then
            FLTO_OPT=" -flto=4${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '17' && "$(nproc)" -le '24' ]]; then
            FLTO_OPT=" -flto=3${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '8' && "$(nproc)" -le '16' ]]; then
            FLTO_OPT=" -flto=2${FLTO_COMP_OPT}"
          else
            FLTO_OPT=""
          fi
          if [[ "$FLTO_TOTALMEMMB" -le '3650' || "$INITIALINSTALL" = [yY] ]]; then
            FLTO_OPT=""
          fi
        fi
      else
        if [[ "$FLTO_OPT_COUNT" ]]; then
          FLTO_OPT=" -flto=$FLTO_OPT_COUNT${FLTO_COMP_OPT}"
        else
          if [[ "$(nproc)" -ge '65' ]]; then
            FLTO_OPT=" -flto=12${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '49' && "$(nproc)" -le '64' ]]; then
            FLTO_OPT=" -flto=8${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '33' && "$(nproc)" -le '48' ]]; then
            FLTO_OPT=" -flto=6${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '25' && "$(nproc)" -le '32' ]]; then
            FLTO_OPT=" -flto=4${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '17' && "$(nproc)" -le '24' ]]; then
            FLTO_OPT=" -flto=3${FLTO_COMP_OPT}"
          elif [[ "$(nproc)" -ge '8' && "$(nproc)" -le '16' ]]; then
            FLTO_OPT=" -flto=2${FLTO_COMP_OPT}"
          else
            FLTO_OPT=""
          fi
          if [[ "$FLTO_TOTALMEMMB" -le '3650' || "$INITIALINSTALL" = [yY] ]]; then
            FLTO_OPT=""
          fi
        fi
      fi
    else
      if [[ "$NGX_LDMOLD" = [yY] ]]; then
        # mold linker now supports LTO
        # https://github.com/rui314/mold
        FLTO_OPT=' -flto'
      else
        FLTO_OPT=' -flto'
      fi
    fi
      if [[ -f /usr/local/nginx/modules/ngx_http_js_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_http_js_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_http_js_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_http_js_module.so.old
      fi
      if [[ -f /usr/local/nginx/modules/ngx_stream_js_module.so && "$NGXDYNAMIC_MANUALOVERRIDE" != [yY] ]]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_js_module.so
      fi
      if [ -f /usr/local/nginx/modules/ngx_stream_js_module.so.old ]; then
        rm -rf /usr/local/nginx/modules/ngx_stream_js_module.so.old
      fi
  fi
  # echo "sleep"
  # sleep 120

if [[ "$NGINX_GEOIP" = [yY] ]]; then
  if [[ ! -d /usr/share/GeoIP ]]; then
    geoipinstall
  fi
  if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_GEOIP" = [yY] ]]; then
    GEOIPOPT=' --with-http_geoip_module=dynamic'
    if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
      echo "load_module \"modules/ngx_http_geoip_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_geoip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_geoip_module.so.old
    fi
  else
    GEOIPOPT=' --with-http_geoip_module'
    # if NGXDYNAMIC_GEOIP='y' was previously set with nginx 1.9.11+, then the nginx
    # dynamic module /usr/local/nginx/modules/ngx_http_lua_module.so would of been
    # created
    # however, it seems if you then later recompile nginx with NGXDYNAMIC_GEOIP='y'
    # the old dynamic module would still be left in nginx dynamic modules directory
    # this is a check for that old dynamic module and if it exists, remove it
    if [ -f /usr/local/nginx/modules/ngx_http_geoip_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_geoip_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_geoip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_geoip_module.so.old
    fi
  fi
else
  GEOIPOPT=''
    if [ -f /usr/local/nginx/modules/ngx_http_geoip_module.so ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_geoip_module.so
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_geoip_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_geoip_module.so.old
    fi
fi

if [[ "$NGINX_GEOIPTWOLITE" = [yY] ]]; then
  geotwoinccheck
  if [ -f /usr/local/nginx/conf/geoip.conf ]; then
    sed -i 's|^#include /usr/local/nginx/conf/geoip2.conf;|include /usr/local/nginx/conf/geoip2.conf;|' /usr/local/nginx/conf/geoip.conf
  fi
  if [[ ! -f /usr/local/nginx-dep/bin/mmdblookup || ! -f /usr/share/GeoIP/GeoLite2-Country.mmdb ]]; then
    geoiptwolite_install || { NGX_CONFIGURE_ERR=1; return 1; }
  fi
  if [ ! -d ../ngx_http_geoip2_module ]; then
    pushd $DIR_TMP
    git clone https://github.com/leev/ngx_http_geoip2_module
    popd
  elif [ -d ../ngx_http_geoip2_module ]; then
    rm -rf ../ngx_http_geoip2_module
    pushd $DIR_TMP
    git clone https://github.com/leev/ngx_http_geoip2_module
    popd
  fi
  if [[ "$DYNAMIC_SUPPORT" = [yY] && "$NGXDYNAMIC_GEOIPTWOLITE" = [yY] ]]; then
    GEOIPTWOLITEOPT=' --add-dynamic-module=../ngx_http_geoip2_module'
    if [ -f /usr/local/nginx/conf/dynamic-modules.conf ]; then
      echo "load_module \"modules/ngx_http_geoip2_module.so\";" >> /usr/local/nginx/conf/dynamic-modules.conf
    fi
    if [ -f /usr/local/nginx/modules/ngx_http_geoip2_module.so.old ]; then
      rm -rf /usr/local/nginx/modules/ngx_http_geoip2_module.so.old
    fi
  else
    GEOIPTWOLITEOPT=' --add-module=../ngx_http_geoip2_module'
  fi
else
  GEOIPTWOLITEOPT=''
  if [ -f /usr/local/nginx/conf/geoip.conf ]; then
    sed -i 's|^include /usr/local/nginx/conf/geoip2.conf;|#include /usr/local/nginx/conf/geoip2.conf;|' /usr/local/nginx/conf/geoip.conf
  fi
fi

# optional NGINX_AUTHJWT, NGINX_KEYVAL, NGINX_RATELIMIT and NGINX_OTEL modules,
# after STREAM is set (nginx-keyval builds a stream module too)
nginx_extra_modules || { NGX_CONFIGURE_ERR=1; return 1; }

  #################################################################################
  modsecurity_install
  #################################################################################

if [[ "$NGINX_THREADS" = [yY] ]]; then
  # NGX_VEREVAL is the word 'angie' for Angie builds, which -ge evaluates as 0
  if [[ "$NGX_VEREVAL" -ge '10800' ]] || [[ "$NGX_VEREVAL" = 'master' ]] || [[ "$NGX_VEREVAL" = 'master-google' ]] || [[ "$NGX_VEREVAL" = 'quic' ]] || [[ "$NGX_VEREVAL" = 'angie' ]]; then
    THREADS=' --with-threads'
  else
    THREADS=""
  fi
else
  THREADS=""
fi  

# Enable TCP Fast Open if system supports it
# https://en.wikipedia.org/wiki/TCP_Fast_Open
if [[ "$CHECK_LXD" != [yY] ]]; then
  fastopenconfig
fi

# on low memory systems <=768MB or when NGINX_GEOIPMEM=n
# optimise nginx memory usage when nginx geoip module is 
# enabled (by default) by changing from in memory caching
# of geoip country, city databases to on disk caching 
ngxgeoipmemtweak

if [[ "$CLANG" = [yY] ]]; then
  # EL8+ installers no longer preinstall clang, and scl_install's EL8 clang
  # branch is unreachable, so install it here for EL8 too
  if [[ "$CENTOS_SIX" = '6' && ! -f /usr/bin/clang ]] || [[ "$CENTOS_SEVEN" = '7' && ! -f /bin/clang ]] || [[ ( "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ) && ! -f /usr/bin/clang ]]; then
    time $YUMDNFBIN -q -y install clang clang-devel${DISABLEREPO_DNF}
  fi
  # ensure devtoolset gcc versions are installed
  # if [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
  #   if [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f1)" -ge '1' ]] && [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f2)" -ge '10' ]] && [[ "$NGINX_PAGESPEED" = [yY] ]] && [[ "$CENTOS_SIX" = '6' ]]; then
  #     scl_install
  #   fi
  # fi
  if [[ "$DEVTOOLSETEIGHT" = [yY] && ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
    if [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f1)" -ge '1' ]] && [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f2)" -ge '10' ]] && [[ "$NGINX_PAGESPEED" = [yY] ]] && [[ "$CENTOS_SIX" = '6' ]]; then
      scl_install
    fi
  fi
  if [[ "$DEVTOOLSETSEVEN" = [yY] && ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
    if [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f1)" -ge '1' ]] && [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f2)" -ge '10' ]] && [[ "$NGINX_PAGESPEED" = [yY] ]] && [[ "$CENTOS_SIX" = '6' ]]; then
      scl_install
    fi
  fi
  if [[ "$DEVTOOLSETSIX" = [yY] && ! -f /opt/rh/devtoolset-6/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
    if [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f1)" -ge '1' ]] && [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f2)" -ge '10' ]] && [[ "$NGINX_PAGESPEED" = [yY] ]] && [[ "$CENTOS_SIX" = '6' ]]; then
      scl_install
    fi
  fi
  # ngx_pagespeed => 1.10
  if [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f1)" -ge '1' ]] && [[ "$(echo "$NGXPGSPEED_VER" | cut -d . -f2)" -ge '10' ]] && [[ "$NGINX_PAGESPEED" = [yY] ]] && [[ "$CENTOS_SIX" = '6' ]]; then
    CCTOOLSET='--gcc-toolchain=/opt/rh/devtoolset-6/root/usr/'
    #CCTOOLSETOPT=' --gcc-toolchain=/opt/rh/devtoolset-4/root/usr/'
    #export CFLAGS="$CCTOOLSET"
  else
    CCTOOLSET=""
    CCTOOLSETOPT=""
  fi
  # ccache compiler has some initial overhead for compiles but speeds up subsequent
  # recompiles. however on initial install ccache has no benefits, so for initial
  # centmin mod install disabling ccache will in theory speed up first time installs

# llbm-toolset-7 for clang 4 isn't ready for centos 6.x yet
# if [[ "$CENTOS_SIX" = '6' && "$CLANG_FOUR" = [yY] ]]; then
#   if [[ ! -f /opt/rh/llvm-toolset-7/root/usr/bin/clang && ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc ]]; then
#     scl_install
#     CLANG_NEWBIN='/opt/rh/llvm-toolset-7/root/usr/bin/clang'
#   elif [[ -f /opt/rh/llvm-toolset-7/root/usr/bin/clang && -f /opt/rh/devtoolset-7/root/usr/bin/gcc ]]; then
#     CLANG_NEWBIN='/opt/rh/llvm-toolset-7/root/usr/bin/clang'
#   else
#     CLANG_NEWBIN='/opt/sbin/llvm-release_40/bin/clang'
#   fi
# elif [[ "$CENTOS_SIX" = '6' && "$CLANG_FIVE" = [yY] ]]; then
#   CLANG_NEWBIN='/opt/sbin/llvm-release_50/bin/clang'
# fi

if [[ "$CENTOS_EIGHT" -eq '8' && "$CLANG" = [yY] ]]; then
  if [[ ! -f /usr/bin/clang ]]; then
    scl_install
    CLANG_NEWBIN='/usr/bin/clang'
  fi
elif [[ "$CENTOS_SEVEN" = '7' && "$CLANG_FOUR" = [yY] ]]; then
  if [[ ! -f /opt/rh/llvm-toolset-7/root/usr/bin/clang && ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc ]]; then
    scl_install
    CLANG_NEWBIN='/opt/rh/llvm-toolset-7/root/usr/bin/clang'
  elif [[ ! -f /opt/rh/llvm-toolset-7/root/usr/bin/clang && -f /opt/rh/devtoolset-7/root/usr/bin/gcc ]]; then
    scl_install
    CLANG_NEWBIN='/opt/rh/llvm-toolset-7/root/usr/bin/clang'
  elif [[ -f /opt/rh/llvm-toolset-7/root/usr/bin/clang && -f /opt/rh/devtoolset-7/root/usr/bin/gcc ]]; then
    CLANG_NEWBIN='/opt/rh/llvm-toolset-7/root/usr/bin/clang'
  else
    CLANG_NEWBIN='/opt/sbin/llvm-release_40/bin/clang'
  fi
elif [[ "$CENTOS_SEVEN" = '7' && "$CLANG_FIVE" = [yY] && -f /opt/rh/llvm-toolset-7/root/usr/bin/clang ]]; then
  CLANG_NEWBIN='/opt/rh/llvm-toolset-7/root/usr/bin/clang'
elif [[ "$CENTOS_SEVEN" = '7' && "$CLANG_FIVE" = [yY] && -f /opt/sbin/llvm-release_50/bin/clang ]]; then
  CLANG_NEWBIN='/opt/sbin/llvm-release_50/bin/clang'
elif [[ "$CENTOS_SEVEN" = '7' && "$CLANG_SIX" = [yY] && -f /opt/sbin/llvm-release_60/bin/clang ]]; then
  CLANG_NEWBIN='/opt/sbin/llvm-release_60/bin/clang'
elif [[ "$CENTOS_SEVEN" = '7' && "$CLANG_SEVEN" = [yY] && -f /opt/rh/llvm-toolset-7.0/root/usr/bin/clang ]]; then
  CLANG_NEWBIN='/opt/rh/llvm-toolset-7.0/root/usr/bin/clang'
elif [[ "$CENTOS_SEVEN" = '7' && "$CLANG_SEVEN" = [yY] && -f /opt/sbin/llvm-release_70/bin/clang ]]; then
  CLANG_NEWBIN='/opt/sbin/llvm-release_70/bin/clang'
elif [[ "$CENTOS_SEVEN" = '7' && "$CLANG_EIGHT" = [yY] && -f /opt/sbin/llvm-release_80/bin/clang ]]; then
  CLANG_NEWBIN='/opt/sbin/llvm-release_80/bin/clang'
elif [[ "$CENTOS_SEVEN" = '7' && "$CLANG_MASTER" = [yY] ]]; then
  CLANG_NEWBIN='/opt/sbin/llvm-release_master/bin/clang'
fi

if [[ "$CENTOS_EIGHT" = '8' && "$CLANG" = [yY] && -f "${CLANG_NEWBIN}" ]] || [[ "$CENTOS_SEVEN" = '7' && "$CLANG_FOUR" = [yY] && -f "${CLANG_NEWBIN}" ]] || [[ "$CENTOS_SEVEN" = '7' && "$CLANG_FIVE" = [yY] && -f "${CLANG_NEWBIN}" ]] || [[ "$CENTOS_SEVEN" = '7' && "$CLANG_SIX" = [yY] && -f "${CLANG_NEWBIN}" ]] || [[ "$CENTOS_SEVEN" = '7' && "$CLANG_SEVEN" = [yY] && -f "${CLANG_NEWBIN}" ]] || [[ "$CENTOS_SEVEN" = '7' && "$CLANG_EIGHT" = [yY] && -f "${CLANG_NEWBIN}" ]]; then
  # if [ -f /opt/sbin/llvm/lib/LLVMgold.so ]; then
  #   LLVMLTO_OPT=' -flto'
  #   # export AR="$BUILD_DIR/llvmgold.binutils/binutils/ar"
  #   # export NM="$BUILD_DIR/llvmgold.binutils/binutils/nm-new"
  #   # export RANLIB=/bin/true
  # else
  #   LLVMLTO_OPT=""
  # fi
  ############################
  if [[ "$INITIALINSTALL" != [yY] ]]; then
    export CC="ccache ${CLANG_NEWBIN}${LLVMLTO_OPT} -ferror-limit=0${CCTOOLSET}"
    export CXX="ccache ${CLANG_NEWBIN}++${LLVMLTO_OPT} -ferror-limit=0"
    export CCACHE_CPP2=yes
    CLANG_CCOPT=' -Wno-sign-compare -Wno-string-plus-int -Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-c++11-compat-deprecated-writable-strings -Wno-write-strings -Wno-unused-command-line-argument'
echo "
export CC=\"ccache ${CLANG_NEWBIN}${LLVMLTO_OPT} -ferror-limit=0${CCTOOLSET}\"
export CXX=\"ccache ${CLANG_NEWBIN}++${LLVMLTO_OPT} -ferror-limit=0\"
export CCACHE_CPP2=yes
CLANG_CCOPT=' -Wno-sign-compare -Wno-string-plus-int -Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-c++11-compat-deprecated-writable-strings -Wno-write-strings -Wno-unused-command-line-argument'"
  else
    export CC="${CLANG_NEWBIN}${LLVMLTO_OPT} -ferror-limit=0${CCTOOLSET}"
    export CXX="${CLANG_NEWBIN}++${LLVMLTO_OPT} -ferror-limit=0"
    # export CCACHE_CPP2=yes
    CLANG_CCOPT=' -Wno-sign-compare -Wno-string-plus-int -Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-c++11-compat-deprecated-writable-strings -Wno-write-strings -Wno-unused-command-line-argument'
echo "  
export CC=\"${CLANG_NEWBIN}${LLVMLTO_OPT} -ferror-limit=0${CCTOOLSET}\"
export CXX=\"${CLANG_NEWBIN}++${LLVMLTO_OPT} -ferror-limit=0\"
# export CCACHE_CPP2=yes
CLANG_CCOPT=' -Wno-sign-compare -Wno-string-plus-int -Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-c++11-compat-deprecated-writable-strings -Wno-write-strings -Wno-unused-command-line-argument'"
  fi
  ############################
  ## clang 4.0 else
else
  ## clang 4.0 else
  ############################
  if [[ "$INITIALINSTALL" != [yY] ]]; then
    export CC="ccache /usr/bin/clang -ferror-limit=0${CCTOOLSET}"
    export CXX="ccache /usr/bin/clang++ -ferror-limit=0"
    export CCACHE_CPP2=yes
    CLANG_CCOPT=' -Wno-sign-compare -Wno-int-conversion -Wno-implicit-function-declaration -Wno-incompatible-library-redeclaration -Wno-format -Wno-string-plus-int -Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-c++11-compat-deprecated-writable-strings -Wno-write-strings -Wno-unused-command-line-argument'
echo "
export CC=\"ccache /usr/bin/clang -ferror-limit=0${CCTOOLSET}\"
export CXX=\"ccache /usr/bin/clang++ -ferror-limit=0\"
export CCACHE_CPP2=yes
CLANG_CCOPT=' -Wno-sign-compare -Wno-int-conversion -Wno-implicit-function-declaration -Wno-incompatible-library-redeclaration -Wno-format -Wno-string-plus-int -Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-c++11-compat-deprecated-writable-strings -Wno-write-strings -Wno-unused-command-line-argument'"
  else
    export CC="/usr/bin/clang -ferror-limit=0${CCTOOLSET}"
    export CXX="/usr/bin/clang++ -ferror-limit=0"
    # export CCACHE_CPP2=yes
    CLANG_CCOPT=' -Wno-sign-compare -Wno-int-conversion -Wno-implicit-function-declaration -Wno-incompatible-library-redeclaration -Wno-format -Wno-string-plus-int -Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-c++11-compat-deprecated-writable-strings -Wno-write-strings -Wno-unused-command-line-argument'
echo "  
export CC=\"/usr/bin/clang -ferror-limit=0${CCTOOLSET}\"
export CXX=\"/usr/bin/clang++ -ferror-limit=0\"
# export CCACHE_CPP2=yes
CLANG_CCOPT=' -Wno-sign-compare -Wno-int-conversion -Wno-implicit-function-declaration -Wno-incompatible-library-redeclaration -Wno-format -Wno-string-plus-int -Wno-deprecated-declarations -Wno-unused-parameter -Wno-unused-const-variable -Wno-conditional-uninitialized -Wno-mismatched-tags -Wno-sometimes-uninitialized -Wno-parentheses-equality -Wno-tautological-compare -Wno-self-assign -Wno-deprecated-register -Wno-deprecated -Wno-invalid-source-encoding -Wno-pointer-sign -Wno-parentheses -Wno-enum-conversion -Wno-c++11-compat-deprecated-writable-strings -Wno-write-strings -Wno-unused-command-line-argument'"
  fi
  ############################
fi # clang 4.0
else
  CLANG_CCOPT=""
  echo "CLANG_CCOPT=\"\""
fi

# devtoolset-4 usage for ngx_pagespeed 1.10 branch which doesn't support
# centos 6 based gcc 4.4.7
if [[ "$CENTOS_SIX" = '6' && "$CLANG" = [nN] && "$(uname -m)" = 'x86_64' ]]; then
  if [[ ! -f /opt/rh/devtoolset-6/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
  # ensure devtoolset gcc versions are installed
    if [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        scl_install
    fi
    if [[ "$DEVTOOLSETEIGHT" = [yY] && ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        scl_install
    fi
    if [[ "$DEVTOOLSETSEVEN" = [yY] && ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        scl_install
    fi
    if [[ "$DEVTOOLSETSIX" = [yY] && ! -f /opt/rh/devtoolset-6/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        scl_install
    fi
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-6/root/usr/bin/gcc"
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      if [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc ]]; then
        source /opt/rh/devtoolset-9/enable
        DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
        DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
        DEVTOOLSETEIGHT_FALLTHROUGH=""
        DEVTOOLSETEIGHT_EXTRAFLAGS=""
        DEVTOOLSETSEVEN_FALLTHROUGH=""
        DEVTOOLSETSEVEN_EXTRAFLAGS=""
        NGX_GSPLITDWARF='n'
      elif [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]]; then
        source /opt/gcc8/enable
        DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
        DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
        DEVTOOLSETNINE_FALLTHROUGH=""
        DEVTOOLSETNINE_EXTRAFLAGS=""
        DEVTOOLSETSEVEN_FALLTHROUGH=""
        DEVTOOLSETSEVEN_EXTRAFLAGS=""
        NGX_GSPLITDWARF='n'
      elif [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc ]]; then
        source /opt/rh/devtoolset-8/enable
        DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
        DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
        DEVTOOLSETNINE_FALLTHROUGH=""
        DEVTOOLSETNINE_EXTRAFLAGS=""
        DEVTOOLSETSEVEN_FALLTHROUGH=""
        DEVTOOLSETSEVEN_EXTRAFLAGS=""
        NGX_GSPLITDWARF='n'
      elif [[ "$DEVTOOLSETSEVEN" = [yY] ]]; then
        source /opt/rh/devtoolset-7/enable
        DEVTOOLSETSEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
        DEVTOOLSETSEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-format-extra-args'
        DEVTOOLSETNINE_FALLTHROUGH=""
        DEVTOOLSETNINE_EXTRAFLAGS=""
        DEVTOOLSETEIGHT_FALLTHROUGH=""
        DEVTOOLSETEIGHT_EXTRAFLAGS=""
      elif [[ "$DEVTOOLSETSIX" = [yY] ]]; then
        source /opt/rh/devtoolset-6/enable
      else
       source /opt/rh/devtoolset-6/enable
      fi
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      if [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc ]]; then
        source /opt/rh/devtoolset-9/enable
        DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
        DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
        DEVTOOLSETEIGHT_FALLTHROUGH=""
        DEVTOOLSETEIGHT_EXTRAFLAGS=""
        DEVTOOLSETSEVEN_FALLTHROUGH=""
        DEVTOOLSETSEVEN_EXTRAFLAGS=""
      elif [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]]; then
        source /opt/gcc8/enable
        DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
        DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
        DEVTOOLSETNINE_FALLTHROUGH=""
        DEVTOOLSETNINE_EXTRAFLAGS=""
        DEVTOOLSETSEVEN_FALLTHROUGH=""
        DEVTOOLSETSEVEN_EXTRAFLAGS=""
      elif [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc ]]; then
        source /opt/rh/devtoolset-8/enable
        DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
        DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
        DEVTOOLSETNINE_FALLTHROUGH=""
        DEVTOOLSETNINE_EXTRAFLAGS=""
        DEVTOOLSETSEVEN_FALLTHROUGH=""
        DEVTOOLSETSEVEN_EXTRAFLAGS=""
      elif [[ "$DEVTOOLSETSEVEN" = [yY] ]]; then
        source /opt/rh/devtoolset-7/enable
        DEVTOOLSETSEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
        DEVTOOLSETSEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-format-extra-args'
        DEVTOOLSETNINE_FALLTHROUGH=""
        DEVTOOLSETNINE_EXTRAFLAGS=""
        DEVTOOLSETEIGHT_FALLTHROUGH=""
        DEVTOOLSETEIGHT_EXTRAFLAGS=""
      elif [[ "$DEVTOOLSETSIX" = [yY] ]]; then
        source /opt/rh/devtoolset-6/enable
      else
       source /opt/rh/devtoolset-6/enable
      fi
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
    # update devtoolset-9 repo
    # place holder if need to update devtoolset-9 in future
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-9/root/usr/bin/gcc"
    DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
    DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-format-extra-args'
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
    # update devtoolset-8 repo
    # place holder if need to update devtoolset-8 in future
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-8/root/usr/bin/gcc"
    DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
    DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-format-extra-args'
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
    # update devtoolset-7 repo
    # place holder if need to update devtoolset-7 in future
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-7/root/usr/bin/gcc"
    DEVTOOLSETSEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
    DEVTOOLSETSEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-format-extra-args'
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-7/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-7/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
    # update devtoolset-6 repo
    # place holder if need to update devtoolset-6 in future
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-6/root/usr/bin/gcc"
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
    # update devtoolset-4 repo
    # place holder if need to update devtoolset-4 in future
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-6/root/usr/bin/gcc"
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  fi
fi

if [[ "$DEVTOOLSETFIFTTEEN" = [yY] ]] && [[ "$CENTOS_EIGHT" = '8' || "$CENTOS_NINE" = '9' || "$CENTOS_TEN" = '10' ]] && [[ "$CLANG" != [yY] && "$NGINX_DEVTOOLSETGCC" = [yY] ]]; then
  enable_gcc_toolset15 || { NGX_CONFIGURE_ERR=1; return 1; }
  # Use this toolset's default linker, not a path left over from GCC 13/14.
  LD_GOLD_GCCPATH=""
  NGX_GSPLITDWARF='n'
  if [[ " $NGXEXTRA_CCOPT " != *' -std='* ]]; then
    NGXEXTRA_CCOPT="${NGXEXTRA_CCOPT} -std=gnu17"
  fi
else
if [[ "$CENTOS_EIGHT" = '8' && "$CLANG" = [nN] && "$NGINX_DEVTOOLSETGCC" = [yY] ]]; then
  CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
  if [[ ! -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc || ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
    if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFIFTTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc ]] || [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFIFTTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-${GCC_TOOLSET_VER}-gcc gcc-toolset-${GCC_TOOLSET_VER}-gcc-c++ gcc-toolset-${GCC_TOOLSET_VER}-binutils
    fi
    if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFOURTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc ]] || [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFOURTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-14-annobin-annocheck gcc-toolset-14-annobin-docs.noarch gcc-toolset-14-annobin-plugin-gcc gcc-toolset-14-binutils gcc-toolset-14-binutils-devel gcc-toolset-14-dwz gcc-toolset-14-gcc gcc-toolset-14-gcc-c++ gcc-toolset-14-gcc-gfortran gcc-toolset-14-libasan-devel gcc-toolset-14-libatomic-devel gcc-toolset-14-libgccjit gcc-toolset-14-libgccjit-devel gcc-toolset-14-libitm-devel gcc-toolset-14-liblsan-devel gcc-toolset-14-libquadmath-devel gcc-toolset-14-libstdc++-devel gcc-toolset-14-libtsan-devel gcc-toolset-14-libubsan-devel gcc-toolset-14-runtime --skip-broken
    fi
    if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTHIRTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc ]] || [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTHIRTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-13-annobin-annocheck gcc-toolset-13-annobin-docs.noarch gcc-toolset-13-annobin-plugin-gcc gcc-toolset-13-binutils gcc-toolset-13-binutils-devel gcc-toolset-13-dwz gcc-toolset-13-gcc gcc-toolset-13-gcc-c++ gcc-toolset-13-gcc-gfortran gcc-toolset-13-gdb gcc-toolset-13-libasan-devel gcc-toolset-13-libatomic-devel gcc-toolset-13-libgccjit gcc-toolset-13-libgccjit-devel gcc-toolset-13-libgccjit-docs gcc-toolset-13-libitm-devel gcc-toolset-13-liblsan-devel gcc-toolset-13-libquadmath-devel gcc-toolset-13-libstdc++-devel gcc-toolset-13-libtsan-devel gcc-toolset-13-libubsan-devel gcc-toolset-13-runtime --skip-broken
    fi
    if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTWELVE" = [yY] && ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc ]] || [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTWELVE" = [yY] && ! -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-12-annobin-annocheck gcc-toolset-12-annobin-docs.noarch gcc-toolset-12-annobin-plugin-gcc gcc-toolset-12-binutils gcc-toolset-12-binutils-devel gcc-toolset-12-dwz gcc-toolset-12-gcc gcc-toolset-12-gcc-c++ gcc-toolset-12-gcc-gfortran gcc-toolset-12-gdb gcc-toolset-12-libasan-devel gcc-toolset-12-libatomic-devel gcc-toolset-12-libgccjit gcc-toolset-12-libgccjit-devel gcc-toolset-12-libgccjit-docs gcc-toolset-12-libitm-devel gcc-toolset-12-liblsan-devel gcc-toolset-12-libquadmath-devel gcc-toolset-12-libstdc++-devel gcc-toolset-12-libtsan-devel gcc-toolset-12-libubsan-devel gcc-toolset-12-runtime --skip-broken
    fi
    if [[ "$CENTOSVER_NUMERIC" -ge '87' && "$DEVTOOLSETTWELVE" = [yY] && ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc ]] || [[ "$CENTOSVER_NUMERIC" -ge '87' && "$DEVTOOLSETTWELVE" = [yY] && ! -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-12-annobin-annocheck gcc-toolset-12-annobin-docs.noarch gcc-toolset-12-annobin-plugin-gcc gcc-toolset-12-binutils gcc-toolset-12-binutils-devel gcc-toolset-12-dwz gcc-toolset-12-gcc gcc-toolset-12-gcc-c++ gcc-toolset-12-gcc-gfortran gcc-toolset-12-gdb gcc-toolset-12-libasan-devel gcc-toolset-12-libatomic-devel gcc-toolset-12-libgccjit gcc-toolset-12-libgccjit-devel gcc-toolset-12-libgccjit-docs gcc-toolset-12-libitm-devel gcc-toolset-12-liblsan-devel gcc-toolset-12-libquadmath-devel gcc-toolset-12-libstdc++-devel gcc-toolset-12-libtsan-devel gcc-toolset-12-libubsan-devel gcc-toolset-12-runtime --skip-broken
    fi
    if [[ "$DEVTOOLSETELEVEN" = [yY] && ! -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc ]] || [[ "$DEVTOOLSETELEVEN" = [yY] && ! -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-11-runtime gcc-toolset-11-toolchain gcc-toolset-11-binutils gcc-toolset-11-binutils-devel gcc-toolset-11-gcc gcc-toolset-11-gcc-c++ gcc-toolset-11-libatomic-devel gcc-toolset-11-libstdc++-devel gcc-toolset-11-ltrace gcc-toolset-11-make gcc-toolset-11-make-devel gcc-toolset-11-annobin-plugin-gcc gcc-toolset-11-annobin-annocheck gcc-toolset-11-gdb gcc-toolset-11-dwz gcc-toolset-11-elfutils gcc-toolset-11-elfutils-devel gcc-toolset-11-elfutils-libs gcc-toolset-11-strace gcc-toolset-11-gcc-gfortran gcc-toolset-11-elfutils-libelf gcc-toolset-11-elfutils-libelf-devel gcc-toolset-11-libasan-devel gcc-toolset-11-libgccjit-devel gcc-toolset-11-libitm-devel gcc-toolset-11-liblsan-devel gcc-toolset-11-libquadmath-devel gcc-toolset-11-libtsan-devel gcc-toolset-11-libubsan-devel gcc-toolset-11-elfutils-debuginfod-client gcc-toolset-11-elfutils-debuginfod-client-devel gcc-toolset-11-elfutils-libs gcc-toolset-11-annobin-docs gcc-toolset-11-libgccjit gcc-toolset-11-libgccjit-devel gcc-toolset-11-libgccjit-docs --skip-broken
    fi
    if [[ "$DEVTOOLSETTEN" = [yY] && ! -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc ]] || [[ "$DEVTOOLSETTEN" = [yY] && ! -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-10-binutils gcc-toolset-10-gcc gcc-toolset-10-gcc-c++
    fi
    if [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc ]] || [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-9-binutils gcc-toolset-9-gcc gcc-toolset-9-gcc-c++
    fi
    if [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFIFTTEEN" = [yY] && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc ]]; then
      DEVTOOLSETFIFTTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETFIFTTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        enable_gcc_toolset15 || return 1
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        enable_gcc_toolset15 || return 1
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETFOURTEEN" = [yY] && -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-14/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-14/root/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-14/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-14/root/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTHIRTEEN" = [yY] && -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-13/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-13/root/usr/libexec/gcc/x86_64-redhat-linux/13/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-13/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-13/root/usr/libexec/gcc/x86_64-redhat-linux/13/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$CENTOSVER_NUMERIC" -ge '89' && "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETTWELVE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-12/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-12/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$CENTOSVER_NUMERIC" -ge '87' && "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETTWELVE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-12/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-12/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-error=vla-parameter -Wno-unused-variable -Wno-format'
      DEVTOOLSETELEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-error=vla-parameter -Wno-unused-variable -Wno-format'
      DEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc ]]; then
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result'
      DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETEIGHT" = [yY] ]]; then
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0'
      DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    fi
  elif [[ -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]] || [[ -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]] || [[ -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]] || [[ -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-12/root/usr/bin/g++ ]] || [[ -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-13/root/usr/bin/g++ ]] || [[ -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc || -f /opt/rh/gcc-toolset-14/root/usr/bin/g++ ]]; then
    if [[ "$DEVTOOLSETELEVEN" = [yY] && ! -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc ]] || [[ "$DEVTOOLSETELEVEN" = [yY] && ! -f /opt/rh/gcc-toolset-11/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-11-runtime gcc-toolset-11-toolchain gcc-toolset-11-binutils gcc-toolset-11-binutils-devel gcc-toolset-11-gcc gcc-toolset-11-gcc-c++ gcc-toolset-11-libatomic-devel gcc-toolset-11-libstdc++-devel gcc-toolset-11-ltrace gcc-toolset-11-make gcc-toolset-11-make-devel gcc-toolset-11-annobin-plugin-gcc gcc-toolset-11-annobin-annocheck gcc-toolset-11-gdb gcc-toolset-11-dwz gcc-toolset-11-elfutils gcc-toolset-11-elfutils-devel gcc-toolset-11-elfutils-libs gcc-toolset-11-strace gcc-toolset-11-gcc-gfortran gcc-toolset-11-elfutils-libelf gcc-toolset-11-elfutils-libelf-devel gcc-toolset-11-libasan-devel gcc-toolset-11-libgccjit-devel gcc-toolset-11-libitm-devel gcc-toolset-11-liblsan-devel gcc-toolset-11-libquadmath-devel gcc-toolset-11-libtsan-devel gcc-toolset-11-libubsan-devel gcc-toolset-11-elfutils-debuginfod-client gcc-toolset-11-elfutils-debuginfod-client-devel gcc-toolset-11-elfutils-libs gcc-toolset-11-annobin-docs gcc-toolset-11-libgccjit gcc-toolset-11-libgccjit-devel gcc-toolset-11-libgccjit-docs
    fi
    if [[ "$DEVTOOLSETTEN" = [yY] && ! -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc ]] || [[ "$DEVTOOLSETTEN" = [yY] && ! -f /opt/rh/gcc-toolset-10/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-10-binutils gcc-toolset-10-gcc gcc-toolset-10-gcc-c++
    fi
    if [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc ]] || [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/gcc-toolset-9/root/usr/bin/g++ ]]; then
        yum -y install gcc-toolset-9-binutils gcc-toolset-9-gcc gcc-toolset-9-gcc-c++
    fi
    if [[ "$DEVTOOLSETFIFTTEEN" = [yY] && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc ]]; then
      DEVTOOLSETFIFTTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETFIFTTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        enable_gcc_toolset15 || return 1
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        enable_gcc_toolset15 || return 1
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETFOURTEEN" = [yY] && -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-14/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-14/root/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-14/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-14/root/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETTHIRTEEN" = [yY] && -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-13/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-13/root/usr/libexec/gcc/x86_64-redhat-linux/13/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-13/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-13/root/usr/libexec/gcc/x86_64-redhat-linux/13/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
      DEVTOOLSETTWELVE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-12/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-12/enable
        LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/gcc-toolset-11/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-error=vla-parameter -Wno-unused-variable -Wno-format'
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/gcc-toolset-10/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result -Wno-error=vla-parameter -Wno-unused-variable -Wno-format'
      DEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/gcc-toolset-9/root/usr/bin/gcc ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result'
      DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/gcc-toolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/gcc-toolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETEIGHT" = [yY] ]]; then
      DEVTOOLSETFOURTEEN_FALLTHROUGH=""
      DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
      DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
      DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
      DEVTOOLSETTWELVE_FALLTHROUGH=""
      DEVTOOLSETTWELVE_EXTRAFLAGS=""
      DEVTOOLSETELEVEN_FALLTHROUGH=""
      DEVTOOLSETELEVEN_EXTRAFLAGS=""
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0'
      DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    fi
  fi
fi

# devtoolset-4 usage of GCC 4.9 even for CentOS7
if [[ "$CENTOS_SEVEN" = '7' && "$CLANG" = [nN] && "$NGINX_DEVTOOLSETGCC" = [yY] ]]; then
  if [[ ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/devtoolset-10/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]] || [[ ! -f /opt/rh/devtoolset-11/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
    if [[ "$DEVTOOLSETELEVEN" = [yY] && ! -f /opt/rh/devtoolset-11/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
        scl_install
    elif [[ "$DEVTOOLSETTEN" = [yY] && ! -f /opt/rh/devtoolset-10/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
        scl_install
    elif [[ "$DEVTOOLSETNINE" = [yY] && ! -f /opt/rh/devtoolset-9/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
        scl_install
    elif [[ "$DEVTOOLSETEIGHT" = [yY] && ! -f /opt/rh/devtoolset-8/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
        scl_install
    elif [[ "$DEVTOOLSETSEVEN" = [yY] && ! -f /opt/rh/devtoolset-7/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
        scl_install
    elif [[ "$DEVTOOLSETSIX" = [yY] && ! -f /opt/rh/devtoolset-6/root/usr/bin/gcc || ! -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
        scl_install
    fi
    if [[ "$DEVTOOLSETSEVEN" = [yY] ]]; then
      export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-7/root/usr/bin/gcc"
      DEVTOOLSETSEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
      DEVTOOLSETSEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-format-extra-args'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
    elif [[ "$DEVTOOLSETSIX" = [yY] ]]; then
      export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-6/root/usr/bin/gcc"
    else
      export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-6/root/usr/bin/gcc"
    fi
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]]; then
      DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result'
      DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/gcc9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/gcc9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]]; then
      DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
      DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/gcc8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/gcc8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/devtoolset-11/root/usr/bin/gcc ]]; then
      DEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result -Wno-vla-parameter -Wno-stringop-overflow'
      DEVTOOLSETELEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wno-vla-parameter -Wno-stringop-overflow'
      DEVTOOLSETTEN_FALLTHROUGH=""
      DEVTOOLSETTEN_EXTRAFLAGS=""
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      export LTO_LDFLAGS="-Wno-stringop-overflow"
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/devtoolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/devtoolset-11/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/devtoolset-10/root/usr/bin/gcc ]]; then
      DEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result -Wno-stringop-overflow'
      DEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args -Wno-vla-parameter -Wno-stringop-overflow'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      export LTO_LDFLAGS="-Wno-stringop-overflow"
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/devtoolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/devtoolset-10/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc ]]; then
      DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result'
      DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETEIGHT_FALLTHROUGH=""
      DEVTOOLSETEIGHT_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/devtoolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/devtoolset-9/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc ]]; then
      DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
      DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
      DEVTOOLSETNINE_FALLTHROUGH=""
      DEVTOOLSETNINE_EXTRAFLAGS=""
      DEVTOOLSETSEVEN_FALLTHROUGH=""
      DEVTOOLSETSEVEN_EXTRAFLAGS=""
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/devtoolset-8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
        NGX_GSPLITDWARF='n'
      else
        source /opt/rh/devtoolset-8/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
        NGX_GSPLITDWARF='n'
      fi
    elif [[ "$DEVTOOLSETSEVEN" = [yY] ]]; then
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/devtoolset-7/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
      else
        source /opt/rh/devtoolset-7/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
      fi
    elif [[ "$DEVTOOLSETSIX" = [yY] ]]; then
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/devtoolset-6/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
      else
        source /opt/rh/devtoolset-6/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
      fi
    else
      if [[ "$INITIALINSTALL" != [yY] ]]; then
        source /opt/rh/devtoolset-6/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="ccache gcc"
        export CXX="ccache g++"
      else
        source /opt/rh/devtoolset-6/enable
        which gcc
        which g++
        unset CC
        unset CXX
        export CC="gcc"
        export CXX="g++"
      fi
    fi
  elif [[ "$DEVTOOLSETNINE" = [yY] ]] && [[ -f /opt/gcc9/bin/gcc && -f /opt/gcc9/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/gcc9/bin/gcc"
    DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result'
    DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    NGX_GSPLITDWARF='n'
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/gcc9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/gcc9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETEIGHT" = [yY] ]] && [[ -f /opt/gcc8/bin/gcc && -f /opt/gcc8/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/gcc8/bin/gcc"
    DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
    DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    NGX_GSPLITDWARF='n'
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/gcc8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/gcc8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETELEVEN" = [yY] && -f /opt/rh/devtoolset-11/root/usr/bin/gcc && -f /opt/rh/devtoolset-11/root/usr/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-11/root/usr/bin/gcc"
    DEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result -Wno-vla-parameter'
    DEVTOOLSETELEVEN_EXTRAFLAGS=' -fcode-hoisting'
    DEVTOOLSETTEN_FALLTHROUGH=""
    DEVTOOLSETTEN_EXTRAFLAGS=""
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-11/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-11/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETTEN" = [yY] && -f /opt/rh/devtoolset-10/root/usr/bin/gcc && -f /opt/rh/devtoolset-10/root/usr/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-10/root/usr/bin/gcc"
    DEVTOOLSETTEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result'
    DEVTOOLSETTEN_EXTRAFLAGS=' -fcode-hoisting'
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-10/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-10/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETNINE" = [yY] && -f /opt/rh/devtoolset-9/root/usr/bin/gcc && -f /opt/rh/devtoolset-9/root/usr/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-9/root/usr/bin/gcc"
    DEVTOOLSETNINE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile -Wno-implicit-function-declaration -Wno-int-conversion -Wno-unused-result -Wno-unused-result'
    DEVTOOLSETNINE_EXTRAFLAGS=' -fcode-hoisting'
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-9/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETEIGHT" = [yY] && -f /opt/rh/devtoolset-8/root/usr/bin/gcc && -f /opt/rh/devtoolset-8/root/usr/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-8/root/usr/bin/gcc"
    DEVTOOLSETEIGHT_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
    DEVTOOLSETEIGHT_EXTRAFLAGS=' -fcode-hoisting'
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-8/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETSEVEN" = [yY] && -f /opt/rh/devtoolset-7/root/usr/bin/gcc && -f /opt/rh/devtoolset-7/root/usr/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-7/root/usr/bin/gcc"
    DEVTOOLSETSEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-missing-profile'
    DEVTOOLSETSEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-format-extra-args'
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-7/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-7/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ "$DEVTOOLSETSIX" = [yY] && -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-6/root/usr/bin/gcc"
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  elif [[ -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ ]]; then
    export PS_NGX_EXTRA_FLAGS="--with-cc=/opt/rh/devtoolset-6/root/usr/bin/gcc"
    # PS_FLAGS=$(echo " $PS_NGX_EXTRA_FLAGS")
    PS_FLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
    else
      source /opt/rh/devtoolset-6/enable
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
    fi
  fi
fi

# el10 default GCC settings
if [[ "$CENTOS_TEN" -eq '10' && "$CLANG" = [nN] && "$NGINX_DEVTOOLSETGCC" = [yY] ]]; then
  CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
  if [[ "$CENTOSVER_NUMERIC" -ge '100' && "$DEVTOOLSETFIFTTEEN" = [yY] && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc ]]; then
    sar_call
    /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc --version
    /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ --version
  elif [[ "$CENTOSVER_NUMERIC" -ge '100' && "$DEVTOOLSETFOURTEEN" = [yY] && -f /usr/bin/gcc ]]; then
    DEVTOOLSETFOURTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
    DEVTOOLSETFOURTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
    DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
    DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
    DEVTOOLSETTWELVE_FALLTHROUGH=""
    DEVTOOLSETTWELVE_EXTRAFLAGS=""
    DEVTOOLSETELEVEN_FALLTHROUGH=""
    DEVTOOLSETELEVEN_EXTRAFLAGS=""
    DEVTOOLSETTEN_FALLTHROUGH=""
    DEVTOOLSETTEN_EXTRAFLAGS=""
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      # source /opt/rh/gcc-toolset-14/enable
      # LD_GOLD_GCCPATH=' -B/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
      NGX_GSPLITDWARF='n'
    else
      # source /opt/rh/gcc-toolset-14/enable
      # LD_GOLD_GCCPATH=' -B/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
      NGX_GSPLITDWARF='n'
    fi
  fi
fi

# el9 default GCC 11, 12, 13 settings
if [[ "$CENTOS_NINE" -eq '9' && "$CLANG" = [nN] && "$NGINX_DEVTOOLSETGCC" = [yY] ]]; then
  CENTOSVER_NUMERIC=$(echo $CENTOSVER | sed -e 's|\.||g')
  if [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFIFTTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc ]]; then
    if [[ "$(rpm -ql gcc-toolset-${GCC_TOOLSET_VER}-gcc >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
      time yum -y install gcc-toolset-${GCC_TOOLSET_VER}-gcc gcc-toolset-${GCC_TOOLSET_VER}-gcc-c++ gcc-toolset-${GCC_TOOLSET_VER}-binutils
    fi
    sar_call
    /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc --version
    /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/g++ --version
  elif [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFOURTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc ]]; then
    if [[ "$(rpm -ql gcc-toolset-14-gcc >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ "$(rpm -ql gcc-toolset-14-gcc-c++ >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ "$(rpm -ql gcc-toolset-14-binutils >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
      time yum -y install gcc-toolset-14-annobin-annocheck gcc-toolset-14-annobin-docs.noarch gcc-toolset-14-annobin-plugin-gcc gcc-toolset-14-binutils gcc-toolset-14-binutils-devel gcc-toolset-14-dwz gcc-toolset-14-gcc gcc-toolset-14-gcc-c++ gcc-toolset-14-gcc-gfortran gcc-toolset-14-libasan-devel gcc-toolset-14-libatomic-devel gcc-toolset-14-libgccjit gcc-toolset-14-libgccjit-devel gcc-toolset-14-libitm-devel gcc-toolset-14-liblsan-devel gcc-toolset-14-libquadmath-devel gcc-toolset-14-libstdc++-devel gcc-toolset-14-libtsan-devel gcc-toolset-14-libubsan-devel gcc-toolset-14-runtime --skip-broken
    fi
    sar_call
    /opt/rh/gcc-toolset-14/root/usr/bin/gcc --version
    /opt/rh/gcc-toolset-14/root/usr/bin/g++ --version
  elif [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETTHIRTEEN" = [yY] && ! -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc ]]; then
    if [[ "$(rpm -ql gcc-toolset-13-gcc >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ "$(rpm -ql gcc-toolset-13-gcc-c++ >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ "$(rpm -ql gcc-toolset-13-binutils >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
      time yum -y install gcc-toolset-13-annobin-annocheck gcc-toolset-13-annobin-docs.noarch gcc-toolset-13-annobin-plugin-gcc gcc-toolset-13-binutils gcc-toolset-13-binutils-devel gcc-toolset-13-dwz gcc-toolset-13-gcc gcc-toolset-13-gcc-c++ gcc-toolset-13-gcc-gfortran gcc-toolset-13-gdb gcc-toolset-13-libasan-devel gcc-toolset-13-libatomic-devel gcc-toolset-13-libgccjit gcc-toolset-13-libgccjit-devel gcc-toolset-13-libgccjit-docs gcc-toolset-13-libitm-devel gcc-toolset-13-liblsan-devel gcc-toolset-13-libquadmath-devel gcc-toolset-13-libstdc++-devel gcc-toolset-13-libtsan-devel gcc-toolset-13-libubsan-devel gcc-toolset-13-runtime
    fi
    sar_call
    /opt/rh/gcc-toolset-13/root/usr/bin/gcc --version
    /opt/rh/gcc-toolset-13/root/usr/bin/g++ --version
  elif [[ "$CENTOSVER_NUMERIC" -ge '91' && "$DEVTOOLSETTWELVE" = [yY] && ! -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc ]]; then
    if [[ "$(rpm -ql gcc-toolset-12-gcc >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ "$(rpm -ql gcc-toolset-12-gcc-c++ >/dev/null 2>&1; echo $?)" -ne '0' ]] || [[ "$(rpm -ql gcc-toolset-12-binutils >/dev/null 2>&1; echo $?)" -ne '0' ]]; then
      time yum -y install gcc-toolset-12-annobin-annocheck gcc-toolset-12-annobin-docs.noarch gcc-toolset-12-annobin-plugin-gcc gcc-toolset-12-binutils gcc-toolset-12-binutils-devel gcc-toolset-12-dwz gcc-toolset-12-gcc gcc-toolset-12-gcc-c++ gcc-toolset-12-gcc-gfortran gcc-toolset-12-gdb gcc-toolset-12-libasan-devel gcc-toolset-12-libatomic-devel gcc-toolset-12-libgccjit gcc-toolset-12-libgccjit-devel gcc-toolset-12-libgccjit-docs gcc-toolset-12-libitm-devel gcc-toolset-12-liblsan-devel gcc-toolset-12-libquadmath-devel gcc-toolset-12-libstdc++-devel gcc-toolset-12-libtsan-devel gcc-toolset-12-libubsan-devel gcc-toolset-12-runtime
    fi
    sar_call
    /opt/rh/gcc-toolset-12/root/usr/bin/gcc --version
    /opt/rh/gcc-toolset-12/root/usr/bin/g++ --version
  fi
  if [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFIFTTEEN" = [yY] && -f /opt/rh/gcc-toolset-${GCC_TOOLSET_VER}/root/usr/bin/gcc ]]; then
    DEVTOOLSETFIFTTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
    DEVTOOLSETFIFTTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
    DEVTOOLSETFOURTEEN_FALLTHROUGH=""
    DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
    DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
    DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
    DEVTOOLSETTWELVE_FALLTHROUGH=""
    DEVTOOLSETTWELVE_EXTRAFLAGS=""
    DEVTOOLSETELEVEN_FALLTHROUGH=""
    DEVTOOLSETELEVEN_EXTRAFLAGS=""
    DEVTOOLSETTEN_FALLTHROUGH=""
    DEVTOOLSETTEN_EXTRAFLAGS=""
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      enable_gcc_toolset15 || return 1
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
      NGX_GSPLITDWARF='n'
    else
      enable_gcc_toolset15 || return 1
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
      NGX_GSPLITDWARF='n'
    fi
  elif [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETFOURTEEN" = [yY] && -f /opt/rh/gcc-toolset-14/root/usr/bin/gcc ]]; then
    DEVTOOLSETFOURTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
    DEVTOOLSETFOURTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
    DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
    DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
    DEVTOOLSETTWELVE_FALLTHROUGH=""
    DEVTOOLSETTWELVE_EXTRAFLAGS=""
    DEVTOOLSETELEVEN_FALLTHROUGH=""
    DEVTOOLSETELEVEN_EXTRAFLAGS=""
    DEVTOOLSETTEN_FALLTHROUGH=""
    DEVTOOLSETTEN_EXTRAFLAGS=""
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/gcc-toolset-14/enable
      LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-14/root/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
      NGX_GSPLITDWARF='n'
    else
      source /opt/rh/gcc-toolset-14/enable
      LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-14/root/usr/libexec/gcc/x86_64-redhat-linux/14/ld.gold'
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
      NGX_GSPLITDWARF='n'
    fi
  elif [[ "$CENTOSVER_NUMERIC" -ge '93' && "$DEVTOOLSETTHIRTEEN" = [yY] && -f /opt/rh/gcc-toolset-13/root/usr/bin/gcc ]]; then
    DEVTOOLSETFOURTEEN_FALLTHROUGH=""
    DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
    DEVTOOLSETTHIRTEEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-cast-align -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
    DEVTOOLSETTHIRTEEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
    DEVTOOLSETTWELVE_FALLTHROUGH=""
    DEVTOOLSETTWELVE_EXTRAFLAGS=""
    DEVTOOLSETELEVEN_FALLTHROUGH=""
    DEVTOOLSETELEVEN_EXTRAFLAGS=""
    DEVTOOLSETTEN_FALLTHROUGH=""
    DEVTOOLSETTEN_EXTRAFLAGS=""
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/gcc-toolset-13/enable
      LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-13/root/usr/libexec/gcc/x86_64-redhat-linux/13/ld.gold'
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
      NGX_GSPLITDWARF='n'
    else
      source /opt/rh/gcc-toolset-13/enable
      LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-13/root/usr/libexec/gcc/x86_64-redhat-linux/13/ld.gold'
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
      NGX_GSPLITDWARF='n'
    fi
  elif [[ "$CENTOSVER_NUMERIC" -ge '91' && "$DEVTOOLSETTWELVE" = [yY] && -f /opt/rh/gcc-toolset-12/root/usr/bin/gcc ]]; then
    DEVTOOLSETFOURTEEN_FALLTHROUGH=""
    DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
    DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
    DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
    DEVTOOLSETTWELVE_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-cast-align -Wno-implicit-function-declaration -Wno-builtin-declaration-mismatch -Wno-deprecated-declarations -Wno-int-conversion -Wno-unused-result -Wno-vla-parameter -Wno-maybe-uninitialized -Wno-return-local-addr -Wno-array-parameter -Wno-alloc-size-larger-than -Wno-address -Wno-array-bounds -Wno-discarded-qualifiers -Wno-stringop-overread -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-unused-variable -Wno-format -Wno-error=unused-result -Wno-missing-profile -Wno-stringop-overflow -Wno-free-nonheap-object -Wno-discarded-qualifiers -Wno-bad-function-cast -Wno-dangling-pointer -Wno-array-parameter'
    DEVTOOLSETTWELVE_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
    DEVTOOLSETELEVEN_FALLTHROUGH=""
    DEVTOOLSETELEVEN_EXTRAFLAGS=""
    DEVTOOLSETTEN_FALLTHROUGH=""
    DEVTOOLSETTEN_EXTRAFLAGS=""
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      source /opt/rh/gcc-toolset-12/enable
      LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
      NGX_GSPLITDWARF='n'
    else
      source /opt/rh/gcc-toolset-12/enable
      LD_GOLD_GCCPATH=' -B/opt/rh/gcc-toolset-12/root/usr/libexec/gcc/x86_64-redhat-linux/12/ld.gold'
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
      NGX_GSPLITDWARF='n'
    fi
  else
    DEVTOOLSETFOURTEEN_FALLTHROUGH=""
    DEVTOOLSETFOURTEEN_EXTRAFLAGS=""
    DEVTOOLSETTHIRTEEN_FALLTHROUGH=""
    DEVTOOLSETTHIRTEEN_EXTRAFLAGS=""
    DEVTOOLSETTWELVE_FALLTHROUGH=""
    DEVTOOLSETTWELVE_EXTRAFLAGS=""
    DEVTOOLSETELEVEN_FALLTHROUGH=' -Wimplicit-fallthrough=0 -Wno-implicit-function-declaration -Wno-int-conversion -Wno-error=unused-result -Wno-unused-result'
    DEVTOOLSETELEVEN_EXTRAFLAGS=' -fcode-hoisting -Wno-cast-function-type -Wno-format-extra-args'
    DEVTOOLSETTEN_FALLTHROUGH=""
    DEVTOOLSETTEN_EXTRAFLAGS=""
    DEVTOOLSETNINE_FALLTHROUGH=""
    DEVTOOLSETNINE_EXTRAFLAGS=""
    DEVTOOLSETEIGHT_FALLTHROUGH=""
    DEVTOOLSETEIGHT_EXTRAFLAGS=""
    DEVTOOLSETSEVEN_FALLTHROUGH=""
    DEVTOOLSETSEVEN_EXTRAFLAGS=""
    if [[ "$INITIALINSTALL" != [yY] ]]; then
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="ccache gcc"
      export CXX="ccache g++"
      NGX_GSPLITDWARF='n'
    else
      which gcc
      which g++
      unset CC
      unset CXX
      export CC="gcc"
      export CXX="g++"
      NGX_GSPLITDWARF='n'
    fi
  fi
fi  

fi

# intel specific
CPUVENDOR=$(cat /proc/cpuinfo | awk '/vendor_id/ {print $3}' | sort -u | head -n1)
echo
echo "gcc -c -Q -march=native${NGXEXTRA_CCOPT} --help=target | grep -E -- '-mtune|-mprefer-vector-width|-march|-msse|-msse2|-msse2avx|-msse3|-mavx|-msse4|-mssse3|-mpclmul' | tee ${CENTMINLOGDIR}/gcc_native.log"
gcc -c -Q -march=native${NGXEXTRA_CCOPT} --help=target | grep -E -- '-mtune|-mprefer-vector-width|-march|-msse|-msse2|-msse2avx|-msse3|-mavx|-msse4|-mssse3|-mpclmul' | tee ${CENTMINLOGDIR}/gcc_native.log
echo
echo "gcc -c -Q -march=${march_flag}${NGXEXTRA_CCOPT} --help=target | grep -E -- '-mtune|-mprefer-vector-width|-march|-msse|-msse2|-msse2avx|-msse3|-mavx|-msse4|-mssse3|-mpclmul' | tee ${CENTMINLOGDIR}/gcc_x86-64.log"
gcc -c -Q -march=${march_flag}${NGXEXTRA_CCOPT} --help=target | grep -E -- '-mtune|-mprefer-vector-width|-march|-msse|-msse2|-msse2avx|-msse3|-mavx|-msse4|-mssse3|-mpclmul' | tee ${CENTMINLOGDIR}/gcc_x86-64.log
echo
diff -y --suppress-common-lines ${CENTMINLOGDIR}/gcc_native.log ${CENTMINLOGDIR}/gcc_x86-64.log | tee ${CENTMINLOGDIR}/gcc_diff_native-vs-x86-64.log
echo
grep -E -- '-march=|-mtune|-mavx|-msse4|-mpclmul' ${CENTMINLOGDIR}/gcc_diff_native-vs-x86-64.log
  # if non native target x86-64 is used 
  # pick up important native cpu instructions
  # and manually pass them to x86-64 target
  if [[ "$MARCH_TARGETNATIVE" = [yY] ]]; then
    GCC_NONNATIVEFLAGS=""
  else
    GCC_NONNATIVEFLAGS=" $(grep -E -- '-march=|-mtune|-mavx|-msse4|-mpclmul' ${CENTMINLOGDIR}/gcc_native.log | grep -E -v 'march|mtune|avx512' | grep enabled | sed -e 's|\[||g' -e 's|\]||g' -e 's|enabled||g'| xargs)"
    echo
    echo "gcc -c -Q -march=${march_flag}${GCC_NONNATIVEFLAGS}${NGXEXTRA_CCOPT} --help=target | grep -E -- '-mtune|-mprefer-vector-width|-march|-msse|-msse2|-msse2avx|-msse3|-mavx|-msse4|-mssse3|-mpclmul' | tee ${CENTMINLOGDIR}/gcc_x86-64-non-native.log"
    gcc -c -Q -march=${march_flag}${GCC_NONNATIVEFLAGS}${NGXEXTRA_CCOPT} --help=target | grep -E -- '-mtune|-mprefer-vector-width|-march|-msse|-msse2|-msse2avx|-msse3|-mavx|-msse4|-mssse3|-mpclmul' | tee ${CENTMINLOGDIR}/gcc_x86-64-non-native.log
  fi
  echo
  echo "GCC_NONNATIVEFLAGS=$GCC_NONNATIVEFLAGS"
  echo
  gcc -v
  echo

NGINX_CPU_MARCH=$(gcc -c -Q -march=native --help=target | awk '/  -march/ {print $2}' | head -n1 )
if [[ "$GCC_FALIGN_FUNCTION" = [yY] ]] && [[ "$NGINX_CPU_MARCH" = 'nehalem' || "$NGINX_CPU_MARCH" = 'westmere' || "$NGINX_CPU_MARCH" = 'core2' || "$NGINX_CPU_MARCH" = 'bonnell' || "$NGINX_CPU_MARCH" = 'silvermont' ]]; then
  NGINX_FALIGN_FUCTION_OPT=''
elif [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -gt '40805' && "$GCC_FALIGN_FUNCTION" = [yY] ]]; then
  NGINX_FALIGN_FUCTION_OPT=' -falign-functions=32'
else
  NGINX_FALIGN_FUCTION_OPT=''
fi

if [[ "$CLANG" = [nN] ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' ]] && [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' ]]; then
  CCM=64
  MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}${GCC_NONNATIVEFLAGS}${NGX_FOPENOPT}${NGINX_FALIGN_FUCTION_OPT} "
elif [[ -f "${CLANG_NEWBIN}" && "$CLANG" = [yY] ]] && [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' ]] && [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' ]]; then
  CCM=64
  MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}${NGX_FOPENOPT} "
elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' ]]; then
  CCM=64
  MTUNEOPT="-m${CCM} -mtune=native${NGX_FOPENOPT} "
elif [[ "$(uname -m)" = 'x86_64' && "$CPUVENDOR" = 'AuthenticAMD' ]]; then
  CCM=64
  MTUNEOPT="-m${CCM} -march=${MARCH_TARGET}${NGX_FOPENOPT} "
elif [[ "$(uname -m)" != 'x86_64' && "$CPUVENDOR" = 'GenuineIntel' ]]; then
  CCM=32
  MTUNEOPT="-m${CCM} -mtune=generic${NGX_FOPENOPT} "
else
  MTUNEOPT=""
fi

if [[ "$CLANG" = [yY] ]]; then
  if [[ "$NGINX_PASSENGER" = [yY] ]]; then
    # https://community.centminmod.com/posts/36274/
    GCC_OPTLEVEL=' -O2'
  else
    if [[ "$LOWMEM_INSTALL" = [yY] ]]; then
      GCC_OPTLEVEL=' -O2'
    else
      if [[ "$NGINX_HPACK" = [yY] ]]; then
        GCC_OPTLEVEL=" -O3 -Wno-strict-aliasing"
      else
        GCC_OPTLEVEL=' -O3'
      fi
    fi
  fi
  FSTACKPROTECT='-fstack-protector-strong'
else
  if [[ "$NGINX_PASSENGER" = [yY] ]]; then
    # https://community.centminmod.com/posts/36274/
    GCC_OPTLEVEL=' -O2'
  else
    if [[ "$LOWMEM_INSTALL" = [yY] ]]; then
      GCC_OPTLEVEL=' -O2'
    else
      if [[ "$NGINX_HPACK" = [yY] ]]; then
        GCC_OPTLEVEL=" -O3 -Wno-strict-aliasing"
      else
        GCC_OPTLEVEL=' -O3'
      fi
    fi
  fi
  if [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -lt '40805' ]]; then
    FSTACKPROTECT='-fstack-protector'
  elif [[ -f /opt/rh/devtoolset-6/root/usr/bin/gcc && -f /opt/rh/devtoolset-6/root/usr/bin/g++ && "$CENTOS_SIX" = '6' ]]; then
    FSTACKPROTECT='-fstack-protector-strong'
  elif [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' ]]; then
    FSTACKPROTECT='-fstack-protector-strong'
  else
    FSTACKPROTECT='-fstack-protector'
  fi
fi

# nginx 1.11.5+ has removed --with-ipv6 option and 
# auto detects ipv6 support instead
# http://hg.nginx.org/nginx/rev/a6d116645c51
echo "NGINX_IPV variable DETECT_NGXVER=$DETECT_NGXVER"
if [[ "$DETECT_NGXVER" -ge '1011005' ]]; then
  IPVSIXOPT=""
  NGINX_IPV='y'
else
  if [[ "$NGINX_IPV" = [yY] ]]; then
    IPVSIXOPT=' --with-ipv6'
  else
    IPVSIXOPT=""
  fi
fi

if [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$NGX_GSPLITDWARF" = [yY] ]]; then
  if [[ "$DEVTOOLSETTEN" = [yY] || "$DEVTOOLSETELEVEN" = [yY] || "$DEVTOOLSETTWELVE" = [yY] ]]; then
    SET_NGXEXTRA_CCOPT="${NGXEXTRA_CCOPT}"
  else
    SET_NGXEXTRA_CCOPT=" -gsplit-dwarf${NGXEXTRA_CCOPT}"
  fi
else
  SET_NGXEXTRA_CCOPT="${NGXEXTRA_CCOPT}"
fi
if [[ "$(gcc --version | head -n1 | awk '{print $3}' | cut -d . -f1-3 | sed "s|\.|0|g")" -ge '40805' && "$NGX_LDGOLD" = [yY] ]] || [[ "$CLANG" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
  # clang 4.0 compile doesn't include the lib/LLVMgold.so linker by default, so only GCC and clang 3.4.2 do
  if [[ "$CLANG_FOUR" = [Yy] ]]; then
    NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
  elif [[ "$CLANG_FIVE" = [Yy] ]]; then
    NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
  elif [[ "$CLANG_SIX" = [Yy] ]]; then
    NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
  elif [[ "$CLANG_SEVEN" = [Yy] ]]; then
    NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
  elif [[ "$CLANG_EIGHT" = [Yy] ]]; then
    NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
  elif [[ "$CLANG_MASTER" = [Yy] ]]; then
    NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
  else
    if [[ "$CLANG" = [yY] ]]; then
      if [[ "$CLANG_EIGHT" = [Yy] ]]; then
        NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
      elif [[ "$CLANG_SEVEN" = [Yy] ]]; then
        NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
      elif [[ "$CLANG_SIX" = [Yy] ]]; then
        NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
      else
        if [[ "$NGINX_GEOIPTWOLITE" = [yY] || "$CLANG" = [yY] ]]; then
          # GeoIP2 Lite fails to compile with -fuse-ld=gold
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT"
        else
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT -fuse-ld=gold"
        fi
      fi
      # NGXEXTRA_LDGOLDCCOPT=$(echo $NGXEXTRA_LDGOLDCCOPT | sed 's/-fuse-ld=gold//')
      echo "CLANG NGXEXTRA_LDGOLDCCOPT=$NGXEXTRA_LDGOLDCCOPT"
      echo "CLANG FLTO_OPT=$FLTO_OPT"
    else
      if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]]; then 
        NGINX_MOLDOPT=' -fuse-ld=mold'
      else
        NGINX_MOLDOPT=' -B/usr/bin/mold'
      fi
      if [[ "$DEVTOOLSETFIFTTEEN" = [yY] ]]; then
        SET_LD_GOLD_GCC_PATH=" -fuse-ld=bfd"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGX_LDGOLD" = [yY] ]] && [[ "$DEVTOOLSETTWELVE" = [yY] || "$DEVTOOLSETTHIRTEEN" = [yY] || "$DEVTOOLSETFOURTEEN" = [yY] ]]; then
        SET_LD_GOLD_GCC_PATH="${LD_GOLD_GCCPATH}"
      elif [[ "$NGX_LDGOLD" = [yY] ]]; then
        SET_LD_GOLD_GCC_PATH=" -fuse-ld=gold"
      fi
      if [[ "$NGINX_GEOIPTWOLITE" = [yY] ]]; then
        # GeoIP2 Lite fails to compile with -fuse-ld=gold
        if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDMOLD" = [yY] && -f /usr/bin/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${NGINX_MOLDOPT} -ffat-lto-objects"
          echo "1 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -B/usr/local/libexec/mold -ffat-lto-objects"
          echo "2 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -ffat-lto-objects"
          echo "3 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDMOLD" = [yY] && -f /usr/bin/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${NGINX_MOLDOPT} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "4 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -B/usr/local/libexec/mold -fno-fat-lto-objects -fuse-linker-plugin"
          echo "5 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "6 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"

        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" != [yY] && "$NGX_LDMOLD" = [yY] && -f /usr/bin/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${NGINX_MOLDOPT}"
          echo "7 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" != [yY] && "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -B/usr/local/libexec/mold"
          echo "8 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" != [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH}"
          echo "9 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -ffat-lto-objects"
          echo "10 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "11 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "12 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -ffat-lto-objects"
          echo "13 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "14 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -ffat-lto-objects"
          echo "15 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINX_FATLTO_OBJECTS" != [yY] && "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -B/usr/local/libexec/mold"
          echo "16 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINX_FATLTO_OBJECTS" != [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH}"
          echo "17 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINX_NOFATLTO_OBJECTS" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "18 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINX_FATLTO_OBJECTS" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -ffat-lto-objects"
          echo "19 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        else
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}"
          echo "20 NGINX_GEOIPTWOLITE=y $NGXEXTRA_LDGOLDCCOPT"
        fi
        echo "GCC GEOIP2 Lite NGXEXTRA_LDGOLDCCOPT=$NGXEXTRA_LDGOLDCCOPT"
      else

        if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDMOLD" = [yY] && -f /usr/bin/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${NGINX_MOLDOPT} -ffat-lto-objects"
          echo "1 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -B/usr/local/libexec/mold -ffat-lto-objects"
          echo "2 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -ffat-lto-objects"
          echo "3 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDMOLD" = [yY] && -f /usr/bin/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${NGINX_MOLDOPT} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "4 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -B/usr/local/libexec/mold -fno-fat-lto-objects -fuse-linker-plugin"
          echo "5 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "6 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"

        elif [[ "$NGX_LDMOLD" = [yY] && -f /usr/bin/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${NGINX_MOLDOPT}"
          echo "7 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT} -B/usr/local/libexec/mold"
          echo "8 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -ffat-lto-objects"
          echo "9 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "10 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINX_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -ffat-lto-objects"
          echo "11 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINX_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -fno-fat-lto-objects -fuse-linker-plugin"
          echo "12 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        elif [[ "$NGX_LDGOLD" = [yY] ]]; then
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}${SET_LD_GOLD_GCC_PATH}"
          echo "13 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        else
          NGXEXTRA_LDGOLDCCOPT="$NGXEXTRA_LDGOLDCCOPT${FLTO_OPT}"
          echo "14 NGINX_GEOIPTWOLITE=n $NGXEXTRA_LDGOLDCCOPT"
        fi
        echo "GCC NGXEXTRA_LDGOLDCCOPT=$NGXEXTRA_LDGOLDCCOPT"
      fi
      if [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXOPENSSL_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" ${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -fno-fat-lto-objects -fuse-linker-plugin"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXOPENSSL_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" ${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -ffat-lto-objects"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXOPENSSL_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [nN] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" ${FLTO_OPT} -fno-fat-lto-objects -fuse-linker-plugin"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXOPENSSL_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [nN] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" ${FLTO_OPT} -ffat-lto-objects"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXOPENSSL_FATLTO_OBJECTS" != [yY] && "$NGX_LDMOLD" = [yY] && -f /usr/bin/mold && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" -B/usr/bin/mold"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXOPENSSL_FATLTO_OBJECTS" != [yY] && "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" -B/usr/local/libexec/mold"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXOPENSSL_FATLTO_OBJECTS" != [yY] && "$NGX_LDGOLD" = [yY] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS="${SET_LD_GOLD_GCC_PATH}"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$NGINXOPENSSL_FATLTO_OBJECTS" != [yY] && "$NGX_LDGOLD" = [yY] && "$DETECT_NGXVER" -ge '1015005' && ( "$OPENSSL_VERSION" = 3.* || "$OPENSSL_VERSION" = 4.0.* ) ]]; then
        NGINX_OPENSSLOPT_EXTRAS="${SET_LD_GOLD_GCC_PATH}"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINXOPENSSL_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" ${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -fno-fat-lto-objects -fuse-linker-plugin"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINXOPENSSL_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [yY] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" ${FLTO_OPT}${SET_LD_GOLD_GCC_PATH} -ffat-lto-objects"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINXOPENSSL_NOFATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [nN] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" ${FLTO_OPT} -fno-fat-lto-objects -fuse-linker-plugin"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINXOPENSSL_FATLTO_OBJECTS" = [yY] && "$NGX_LDGOLD" = [nN] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" ${FLTO_OPT} -ffat-lto-objects"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINXOPENSSL_FATLTO_OBJECTS" != [yY] && "$NGX_LDMOLD" = [yY] && -s /usr/local/libexec/mold && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS=" -B/usr/local/libexec/mold"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      elif [[ "$CENTOS_SEVEN" -eq '7' && "$NGINXOPENSSL_FATLTO_OBJECTS" != [yY] && "$NGX_LDGOLD" = [yY] && "$DETECT_NGXVER" -ge '1015005' && "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
        NGINX_OPENSSLOPT_EXTRAS="${SET_LD_GOLD_GCC_PATH}"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      else
        NGINX_OPENSSLOPT_EXTRAS=""
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
      fi
    fi
  fi
fi

if [[ "$NGINXCOMPILE_FORMATSEC" = [yY] ]]; then
  # FORMATSECURITY_OPT=' -Wformat -Werror=format-security'
  FORMATSECURITY_OPT=' -Wformat'
else
  FORMATSECURITY_OPT=""
fi

if [[ "$NGINXCOMPILE_PIE" = [yY] ]]; then
  if [[ "$CLANG" = [yY] ]]; then
    PIE_LDOPT=" -pie "
  else
    PIE_LDOPT=' -pie '
  fi
  PIE_CCOPT=' -fPIC '
  ZLIBCUSTOM_OPT="$ZLIBCUSTOM_OPT --with-zlib-opt=-fPIC"
else
  PIE_LDOPT=""
  PIE_CCOPT=""
fi

if [[ "$CHECK_LXD" != [yY] ]] && [[ ! -f /proc/user_beancounters && -f /usr/local/nginx/conf/conf.d/virtual.conf ]]; then
    GETSOMAXCON_VALUE=$(sysctl net.core.somaxconn | awk -F  '= ' '{print $2}')
    SET_NGINXBACKLOG=$(($GETSOMAXCON_VALUE/2))
    # take care of non-HTTPS listen backlog socket directive as per ip/port pair rules
    if [ ! -z "$SET_NGINXBACKLOG" ]; then
      # change only the number: keep reuseport, fastopen and the closing semicolon
      sed -i -E "s|backlog=[0-9]+|backlog=$SET_NGINXBACKLOG|" /usr/local/nginx/conf/conf.d/virtual.conf
    fi
fi
if [[ "$CHECK_LXD" != [yY] ]] && [[ "$AUTOHARDTUNE_NGINXBACKLOG" = [yY] && ! -f /proc/user_beancounters && -f "${NGINX_DIRINSTALL}/src/os/unix/ngx_linux_config.h" ]]; then
    # change nginx backlog defaults specifically for HTTPS vhosts as above line for virtual.conf
    # takes care of non-HTTPS vhosts and it's tricky automating backlog directive in listeners for
    # HTTPS vhosts due to ip/port pairing rules for socket directive options which can result in
    # duplication directive option errors you try to set backlog incorrectly on HTTPS vhost once
    # only. Specifically setting backlog listen directive on a HTTPS vhost properly will override
    # whatever custom default is configured here.
    GETSOMAXCON_VALUE=$(sysctl net.core.somaxconn | awk -F  '= ' '{print $2}')
    SET_NGINXBACKLOG=$(($GETSOMAXCON_VALUE/2))
    if [ ! -z "$SET_NGINXBACKLOG" ]; then
      sed -i "s|^#define NGX_LISTEN_BACKLOG .*|#define NGX_LISTEN_BACKLOG        $SET_NGINXBACKLOG|" "${NGINX_DIRINSTALL}/src/os/unix/ngx_linux_config.h"
    fi
    grep 'NGX_LISTEN_BACKLOG' "${NGINX_DIRINSTALL}/src/os/unix/ngx_linux_config.h"
fi

if [[ "$ngver" = 'quic' ]] || [[ "$NGINX_QUIC_SUPPORT" = [yY] && "$DETECT_NGXVER" -ge '1025000' ]] || [[ "$AWS_LC_SWITCH" = [yY] && "$DETECT_NGXVER" -ge '1027000' ]]; then
  # OPENSSLOPT=" --with-openssl=../openssl-quic-nginx"
  OPENSSLOPT=""
fi
nginx_ssl_cert_cache

#    ASK "Would you like to compile nginx with IPv6 support? [y/n] "
#    if [[ "$asknginxipv" = [yY] ]]; then
if [[ "$FPM_NGINX_RPM" = [yY] && "$INITIALINSTALL" = [yY] && "$CENTOS_SEVEN" -eq '7' ]]; then
  # experimental initial install Nginx custom RPM build
  echo
  echo "Skip Nginx configure..."
  echo "FPM_NGINX_RPM=$FPM_NGINX_RPM"
  NGX_CONFIGURE_ERR=0
else
    # force NGXMODULE_ALTORDER='y'
    NGXMODULE_ALTORDER='y'
    SETBUILD_DATE=$(date +"%d%m%y-%H%M%S")
    if [[ "$ORACLELINUX_TEN" -eq '10' ]]; then
      SETBUILD_OS='oraclelinux10'
    elif [[ "$ORACLELINUX_NINE" -eq '9' ]]; then
      SETBUILD_OS='oraclelinux9'
    elif [[ "$ORACLELINUX_EIGHT" -eq '8' ]]; then
      SETBUILD_OS='oraclelinux8'
    elif [[ "$ALMALINUX_TEN" -eq '10' ]]; then
      SETBUILD_OS='almalinux10'
    elif [[ "$ALMALINUX_NINE" -eq '9' ]]; then
      SETBUILD_OS='almalinux9'
    elif [[ "$ROCKYLINUX_TEN" -eq '10' ]]; then
      SETBUILD_OS='rockylinux10'
    elif [[ "$ROCKYLINUX_NINE" -eq '9' ]]; then
      SETBUILD_OS='rockylinux9'
    elif [[ "$ALMALINUX_EIGHT" -eq '8' ]]; then
      SETBUILD_OS='almalinux8'
    elif [[ "$ROCKYLINUX_EIGHT" -eq '8' ]]; then
      SETBUILD_OS='rockylinux8'
    elif [[ "$CENTOS_TEN" -eq '10' ]]; then
      SETBUILD_OS='centos10'
    elif [[ "$CENTOS_NINE" -eq '9' ]]; then
      SETBUILD_OS='centos9'
    elif [[ "$CENTOS_EIGHT" -eq '8' ]]; then
      SETBUILD_OS='centos8'
    elif [[ "$CENTOS_SEVEN" -eq '7' ]]; then
      SETBUILD_OS='centos7'
    elif [[ "$CENTOS_SIX" -eq '6' ]]; then
      SETBUILD_OS='centos6'
    fi
    if [[ -z "$(virt-what)" ]]; then
      SETBUILD_ENV=""
    else
      SETBUILD_ENV="-$(virt-what)"
      SETBUILD_ENV=$(echo $SETBUILD_ENV | tr -d '\n' | sed -e 's| |-|g')
    fi
    # tag nginx builds with centmin mod latest commit for better troubleshooting
    if [ -d "${CM_INSTALLDIR}/.git" ]; then
      CM_COMMIT_LAST="-$(git --git-dir=${CM_INSTALLDIR}/.git rev-parse --short HEAD)"
    else
      CM_COMMIT_LAST=''
    fi
    if [[ "$NGINX_LIBBROTLI" = [yY] ]]; then
      # if ngx_brotli modeule is enabled add it's commit tag to nginx build tag for easier tracking
      BROTLI_COMMIT_LAST="$(git --git-dir=${DIR_TMP}/ngx_brotli/.git rev-parse --short HEAD)"
      NGX_BROTLI_TAG="-br-${BROTLI_COMMIT_LAST}"
    else
      NGX_BROTLI_TAG=''
    fi
    if [[ "$FREENGINX_INSTALL" = [yY] ]]; then
      if [[ "$ngver" = 'angie' ]]; then
        NGX_FREENGINX_TAG=""
      else
        NGX_FREENGINX_TAG='-freengx'
      fi
    fi
    SETBUILD_VALUE="${SETBUILD_DATE}-${SETBUILD_OS}${SETBUILD_ENV}${CM_COMMIT_LAST}${NGX_BROTLI_TAG}${KTLS_BUILD_TAG}${NGX_FREENGINX_TAG}"
    SETBUILD_VALUE=$(echo "$SETBUILD_VALUE" | sed -e 's|\-redhat||g')
    if [[ "$NGINX_SECURED" = [yY] ]]; then
      checksec_check
    fi
    if [[ "$CCACHE_CPP2_DISABLE" = [yY] ]]; then
      # preprocessor and compiler can run together in a single step
      export CCACHE_CPP2=no
    fi
    if [[ "$NGINX_SYMBOLIC_AS_NEEDED" = [yY] ]]; then
      NGINX_SYMBOLIC_AS_NEEDED_OPT=' -Wl,-Bsymbolic-functions -Wl,--as-needed'
      if [[ "$STREAM" = *'--with-stream=dynamic'* && "$STREAMGEOIPOPT" = ' --with-stream_geoip_module' ]]; then
        # dynamic stream module with built-in stream_geoip relies on nginx binary linking libGeoIP
        # which --as-needed drops when nginx binary itself has no GeoIP calls
        NGINX_SYMBOLIC_AS_NEEDED_OPT=' -Wl,-Bsymbolic-functions'
      fi
    fi
    if ! njs_quickjs_build; then
      # the check after ./configure stops the build when njs found no QuickJS
      NJS_QUICKJS_INC_OPT=""
      NJS_QUICKJS_LD_OPT=""
    fi
    if [[ "$NGXMODULE_ALTORDER" = [yY] ]]; then
      if [[ "$asknginxipv" = [yY] || "$NGINX_IPV" = [yY] ]]; then
          pwd
          if [[ "$DYNAMIC_SUPPORT" = [yY] ]]; then
            # initial installs have no modules directory until make install
            if [ -d /usr/local/nginx/modules ]; then
              echo
              echo "dynamic module directory at /usr/local/nginx/modules"
              ls -lah /usr/local/nginx/modules
            fi
            echo
          fi
          echo
          echo "DETECT_NGXVER=$DETECT_NGXVER"
          echo "TLSTHREEOPT=$TLSTHREEOPT"
          echo "OPENSSL_TLSONETHREE=$OPENSSL_TLSONETHREE"
          echo "NGX_LDGOLD=$NGX_LDGOLD"
          echo "NGX_LDMOLD=$NGX_LDMOLD"
          echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
          echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
          echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
          echo "OPENSSL_VERSION=$OPENSSL_VERSION"
          echo "OPENSSL_SYSTEM_USE=$OPENSSL_SYSTEM_USE"
          echo "HTTPTWOOPT=$HTTPTWOOPT"
          echo "NGINX_ZSTD=$NGINX_ZSTD"
          echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
          echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
          echo
          gcc -v
          echo
          echo "nginx configure options (alternate ordering):"
        if [[ "$TLSTHREEOPT" = [yY] && "$OPENSSL_TLSONETHREE" = [yY] ]]; then
           echo "1"
           # --- Debugging Nginx Configure Variables ---
           echo
           echo "DETECT_NGXVER=$DETECT_NGXVER"
           echo "TLSTHREEOPT=$TLSTHREEOPT"
           echo "TLSONETHREE_DETECT=$TLSONETHREE_DETECT"
           echo "OPENSSL_TLSONETHREE=$OPENSSL_TLSONETHREE"
           echo "NGINX_EXPORTLD_OPT=${NGINX_EXPORTLD_OPT}"
           echo "LD_OPENSSL11_OPT=${LD_OPENSSL11_OPT}"
           echo "QUICTLS_LD_OPT=${QUICTLS_LD_OPT}"
           echo "ZLIBCF_OPT=${ZLIBCF_OPT}"
           echo "BORINGSSL_LIBOPT=${BORINGSSL_LIBOPT}"
           echo "AWS_LC_LIBOPT=${AWS_LC_LIBOPT}"
           echo "LIBRESSL_LIBOPT=${LIBRESSL_LIBOPT}"
           echo "LIBBROTLIENC_OPT=${LIBBROTLIENC_OPT}"
           echo "ZSTD_NGINX_LIB_OPT=${ZSTD_NGINX_LIB_OPT}"
           echo "NJS_QUICKJS_LD_OPT=${NJS_QUICKJS_LD_OPT}"
           echo "LRT=${LRT}"
           echo "JEMALLOC_LD=${JEMALLOC_LD}"
           echo "MIMALLOC_LD=${MIMALLOC_LD}"
           echo "PCRE_LD=${PCRE_LD}"
           echo "LUALD_OPT=${LUALD_OPT}"
           echo "PCRE_LDOPT=${PCRE_LDOPT}"
           echo "PIE_LDOPT=${PIE_LDOPT}"
           echo "NGXEXTRA_LDGOLDCCOPT=${NGXEXTRA_LDGOLDCCOPT}"
           echo "CLANG_FLTO_LDOPT=${CLANG_FLTO_LDOPT}"
           echo "NGINX_SYMBOLIC_AS_NEEDED_OPT=${NGINX_SYMBOLIC_AS_NEEDED_OPT}"
           echo "CC_OPENSSL11_OPT=${CC_OPENSSL11_OPT}"
           echo "NGINX_DEBUG_QUIC_OPT=${NGINX_DEBUG_QUIC_OPT}"
           echo "BORINGSSLINC_OPT=${BORINGSSLINC_OPT}"
           echo "AWS_LC_INC_OPT=${AWS_LC_INC_OPT}"
           echo "LIBRESSLINC_OPT=${LIBRESSLINC_OPT}"
           echo "QUICTLS_CC_OPT=${QUICTLS_CC_OPT}"
           echo "ZLIBCFINC_OPT=${ZLIBCFINC_OPT}"
           echo "LIBBROTLIINC_OPT=${LIBBROTLIINC_OPT}"
           echo "ZSTD_NGINX_INC_OPT=${ZSTD_NGINX_INC_OPT}"
           echo "NJS_QUICKJS_INC_OPT=${NJS_QUICKJS_INC_OPT}"
           echo "MTUNEOPT=${MTUNEOPT}"
           echo "PIE_CCOPT=${PIE_CCOPT}"
           echo "GCC_OPTLEVEL=${GCC_OPTLEVEL}"
           echo "FSTACKPROTECT=${FSTACKPROTECT}"
           echo "CLANG_FLTO_OPT=${CLANG_FLTO_OPT}"
           echo "FORMATSECURITY_OPT=${FORMATSECURITY_OPT}"
           echo "LIBATOMIC_NGX_OPTS=${LIBATOMIC_NGX_OPTS}"
           echo "DEVTOOLSETSEVEN_FALLTHROUGH=${DEVTOOLSETSEVEN_FALLTHROUGH}"
           echo "DEVTOOLSETSEVEN_EXTRAFLAGS=${DEVTOOLSETSEVEN_EXTRAFLAGS}"
           echo "DEVTOOLSETEIGHT_FALLTHROUGH=${DEVTOOLSETEIGHT_FALLTHROUGH}"
           echo "DEVTOOLSETEIGHT_EXTRAFLAGS=${DEVTOOLSETEIGHT_EXTRAFLAGS}"
           echo "DEVTOOLSETNINE_FALLTHROUGH=${DEVTOOLSETNINE_FALLTHROUGH}"
           echo "DEVTOOLSETNINE_EXTRAFLAGS=${DEVTOOLSETNINE_EXTRAFLAGS}"
           echo "DEVTOOLSETTEN_FALLTHROUGH=${DEVTOOLSETTEN_FALLTHROUGH}"
           echo "DEVTOOLSETTEN_EXTRAFLAGS=${DEVTOOLSETTEN_EXTRAFLAGS}"
           echo "DEVTOOLSETELEVEN_FALLTHROUGH=${DEVTOOLSETELEVEN_FALLTHROUGH}"
           echo "DEVTOOLSETELEVEN_EXTRAFLAGS=${DEVTOOLSETELEVEN_EXTRAFLAGS}"
           echo "DEVTOOLSETTWELVE_FALLTHROUGH=${DEVTOOLSETTWELVE_FALLTHROUGH}"
           echo "DEVTOOLSETTWELVE_EXTRAFLAGS=${DEVTOOLSETTWELVE_EXTRAFLAGS}"
           echo "DEVTOOLSETTHIRTEEN_FALLTHROUGH=${DEVTOOLSETTHIRTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETTHIRTEEN_EXTRAFLAGS=${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}"
           echo "DEVTOOLSETFOURTEEN_FALLTHROUGH=${DEVTOOLSETFOURTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETFOURTEEN_EXTRAFLAGS=${DEVTOOLSETFOURTEEN_EXTRAFLAGS}"
           echo "DEVTOOLSETFIFTTEEN_FALLTHROUGH=${DEVTOOLSETFIFTTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETFIFTTEEN_EXTRAFLAGS=${DEVTOOLSETFIFTTEEN_EXTRAFLAGS}"
           echo "CLANG_CCOPT=${CLANG_CCOPT}"
           echo "BROTLI_CFLAG=${BROTLI_CFLAG}"
           echo "PCRE_CCOPT=${PCRE_CCOPT}"
           echo "SET_NGXEXTRA_CCOPT=${SET_NGXEXTRA_CCOPT}"
           echo "SETBUILD_VALUE=${SETBUILD_VALUE}"
           echo "WITHCOMPAT_OPT=${WITHCOMPAT_OPT}"
           echo "NGINX_DEBUGOPT=${NGINX_DEBUGOPT}"
           echo "PCRETWO_DISABLEOPT=${PCRETWO_DISABLEOPT}"
           echo "IPVSIXOPT=${IPVSIXOPT}"
           echo "DYNAMICOPT_BEGIN=${DYNAMICOPT_BEGIN}"
           echo "STUBSTATUSOPT=${STUBSTATUSOPT}"
           echo "AUTHREQOPT=${AUTHREQOPT}"
           echo "HTTP_JSONOPT=${HTTP_JSONOPT}"
           echo "ANGIE_ACMEOPT=${ANGIE_ACMEOPT}"
           echo "SECURELINKOPT=${SECURELINKOPT}"
           echo "FLVOPT=${FLVOPT}"
           echo "MPOPT=${MPOPT}"
           echo "RTMPOPT=${RTMPOPT}"
           echo "WITHOPENSSL_OPTECHO=${WITHOPENSSL_OPTECHO}" # Used in the logged command string
           echo "WITHOPENSSL_OPT=${WITHOPENSSL_OPT}"       # Used in the executed command
           echo "VTSOPT=${VTSOPT}"
           echo "LIBATOMICOPT=${LIBATOMICOPT}"
           echo "DYNAMICOPT_MIDDLE=${DYNAMICOPT_MIDDLE}"
           echo "HIDELENGTHOPT=${HIDELENGTHOPT}"
           echo "NGX_IORING_OPT=${NGX_IORING_OPT}"
           echo "BROTLIOPT=${BROTLIOPT}"
           echo "ZSTD_NGINX_OPT=${ZSTD_NGINX_OPT}"
           echo "TESTCOOKIEOPT=${TESTCOOKIEOPT}"
           echo "DYNAMICOPT_AFTERGZIP=${DYNAMICOPT_AFTERGZIP}"
           echo "GEOIPTWOLITEOPT=${GEOIPTWOLITEOPT}"
           echo "PGSPEEDOPT=${PGSPEEDOPT}"
           echo "SUBOPT=${SUBOPT}"
           echo "ADDITIONOPT=${ADDITIONOPT}"
           echo "IMAGEFILTEROPT=${IMAGEFILTEROPT}"
           echo "GEOIPOPT=${GEOIPOPT}"
           echo "NGINX_NJSOPT=${NGINX_NJSOPT}"
           echo "STREAMGEOIPOPT=${STREAMGEOIPOPT}"
           echo "STREAMREALIPOPT=${STREAMREALIPOPT}"
           echo "STREAM_SSLPREREADOPT=${STREAM_SSLPREREADOPT}"
           echo "THREADS=${THREADS}"
           echo "STREAM=${STREAM}"
           echo "NGXSLICEOPT=${NGXSLICEOPT}"
           echo "REALIPOPT=${REALIPOPT}"
           echo "ACCESSKEYOPT=${ACCESSKEYOPT}"
           echo "HTTPCONCATOPT=${HTTPCONCATOPT}"
           echo "FANCYINDEXOPT=${FANCYINDEXOPT}"
           echo "CACHEPURGEOPT=${CACHEPURGEOPT}"
           echo "GPERFOPT=${GPERFOPT}"
           echo "WEBDAVOPT=${WEBDAVOPT}"
           echo "RUBYMODULE=${RUBYMODULE}"
           echo "DEVELKITOPT=${DEVELKITOPT}"
           echo "SETMISCOPT=${SETMISCOPT}"
           echo "ECHOOPT=${ECHOOPT}"
           echo "REDISOPT=${REDISOPT}"
           echo "HTTPREDISOPT=${HTTPREDISOPT}"
           echo "LUAOPT=${LUAOPT}"
           echo "STICKYOPT=${STICKYOPT}"
           echo "UPSTREAMOPT=${UPSTREAMOPT}"
           echo "MEMCOPT=${MEMCOPT}"
           echo "SRCCACHEOPT=${SRCCACHEOPT}"
           echo "HEADERSMOREOPT=${HEADERSMOREOPT}"
           echo "NGXPERLOPT=${NGXPERLOPT}"
           echo "NGXXSLTOPT=${NGXXSLTOPT}"
           echo "PCREJITOPT=${PCREJITOPT}"
           echo "ZLIBNG_OPT=${ZLIBNG_OPT}"
           echo "ZLIBCUSTOM_OPT=${ZLIBCUSTOM_OPT}"
           echo "SPDYOPT=${SPDYOPT}"
           echo "HTTPTWOOPT=${HTTPTWOOPT}"
           echo "NGX_HPACK_OPT=${NGX_HPACK_OPT}"
           echo "HTTP_PUSHOPT=${HTTP_PUSHOPT}"
           echo "OPENSSLOPT=${OPENSSLOPT}"
           echo "OPENSSLOPT_B=${OPENSSLOPT_B}"
           echo "LIBRESSLOPT=${LIBRESSLOPT}"
           echo "BORINGSSLOPT=${BORINGSSLOPT}"
           echo "HTTP_FINGERPRINTOPT=${HTTP_FINGERPRINTOPT}"
           echo "MODSEC_OPT=${MODSEC_OPT}"
           echo "RDNSOPT=${RDNSOPT}"
           echo "AUTHJWTOPT=${AUTHJWTOPT}"
           echo "KEYVALOPT=${KEYVALOPT}"
           echo "RATELIMITOPT=${RATELIMITOPT}"
           echo "OTELOPT=${OTELOPT}"
           echo "DYNAMICOPT_END=${DYNAMICOPT_END}"
           echo "LUAJIT_XCFLAGOPT=${LUAJIT_XCFLAGOPT}"
           echo "CENTMINLOGDIR=${CENTMINLOGDIR}"
           echo "DT=${DT}"
           echo "--- End Debugging Nginx Configure Variables ---"
           echo
           echo "./configure --with-ld-opt=\"${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}\" --with-cc-opt=\"${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}\" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPTECHO}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${HTTP_FINGERPRINTOPT} --with-openssl-opt=\"enable-ec_nistp_64_gcc_128 enable-tls1_3${NGINX_KTLS_OPT}${NGINX_OPENSSLOPT_EXTRAS}\"${LIBRESSLOPT}${BORINGSSLOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT}" | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
           ./configure --with-ld-opt="${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}" --with-cc-opt="${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPT}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${HTTP_FINGERPRINTOPT} --with-openssl-opt="enable-ec_nistp_64_gcc_128 enable-tls1_3${NGINX_KTLS_OPT}${NGINX_OPENSSLOPT_EXTRAS}"${LIBRESSLOPT}${BORINGSSLOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT} | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
           NGX_CONFIGURE_ERR=${PIPESTATUS[0]}
        elif [[ "$TLSTHREEOPT" = [yY] && "$OPENSSL_TLSONETHREE" = [nN] ]]; then
           echo "2"
           # --- Debugging Nginx Configure Variables ---
           echo
           echo "DETECT_NGXVER=$DETECT_NGXVER"
           echo "TLSTHREEOPT=$TLSTHREEOPT"
           echo "TLSONETHREE_DETECT=$TLSONETHREE_DETECT"
           echo "OPENSSL_TLSONETHREE=$OPENSSL_TLSONETHREE"
           echo "NGINX_EXPORTLD_OPT=${NGINX_EXPORTLD_OPT}"
           echo "LD_OPENSSL11_OPT=${LD_OPENSSL11_OPT}"
           echo "QUICTLS_LD_OPT=${QUICTLS_LD_OPT}"
           echo "ZLIBCF_OPT=${ZLIBCF_OPT}"
           echo "BORINGSSL_LIBOPT=${BORINGSSL_LIBOPT}"
           echo "AWS_LC_LIBOPT=${AWS_LC_LIBOPT}"
           echo "LIBRESSL_LIBOPT=${LIBRESSL_LIBOPT}"
           echo "LIBBROTLIENC_OPT=${LIBBROTLIENC_OPT}"
           echo "ZSTD_NGINX_LIB_OPT=${ZSTD_NGINX_LIB_OPT}"
           echo "NJS_QUICKJS_LD_OPT=${NJS_QUICKJS_LD_OPT}"
           echo "LRT=${LRT}"
           echo "JEMALLOC_LD=${JEMALLOC_LD}"
           echo "MIMALLOC_LD=${MIMALLOC_LD}"
           echo "PCRE_LD=${PCRE_LD}"
           echo "LUALD_OPT=${LUALD_OPT}"
           echo "PCRE_LDOPT=${PCRE_LDOPT}"
           echo "PIE_LDOPT=${PIE_LDOPT}"
           echo "NGXEXTRA_LDGOLDCCOPT=${NGXEXTRA_LDGOLDCCOPT}"
           echo "CLANG_FLTO_LDOPT=${CLANG_FLTO_LDOPT}"
           echo "NGINX_SYMBOLIC_AS_NEEDED_OPT=${NGINX_SYMBOLIC_AS_NEEDED_OPT}"
           echo "CC_OPENSSL11_OPT=${CC_OPENSSL11_OPT}"
           echo "NGINX_DEBUG_QUIC_OPT=${NGINX_DEBUG_QUIC_OPT}"
           echo "BORINGSSLINC_OPT=${BORINGSSLINC_OPT}"
           echo "AWS_LC_INC_OPT=${AWS_LC_INC_OPT}"
           echo "LIBRESSLINC_OPT=${LIBRESSLINC_OPT}"
           echo "QUICTLS_CC_OPT=${QUICTLS_CC_OPT}"
           echo "ZLIBCFINC_OPT=${ZLIBCFINC_OPT}"
           echo "LIBBROTLIINC_OPT=${LIBBROTLIINC_OPT}"
           echo "ZSTD_NGINX_INC_OPT=${ZSTD_NGINX_INC_OPT}"
           echo "NJS_QUICKJS_INC_OPT=${NJS_QUICKJS_INC_OPT}"
           echo "MTUNEOPT=${MTUNEOPT}"
           echo "PIE_CCOPT=${PIE_CCOPT}"
           echo "GCC_OPTLEVEL=${GCC_OPTLEVEL}"
           echo "FSTACKPROTECT=${FSTACKPROTECT}"
           echo "CLANG_FLTO_OPT=${CLANG_FLTO_OPT}"
           echo "FORMATSECURITY_OPT=${FORMATSECURITY_OPT}"
           echo "LIBATOMIC_NGX_OPTS=${LIBATOMIC_NGX_OPTS}"
           echo "DEVTOOLSETSEVEN_FALLTHROUGH=${DEVTOOLSETSEVEN_FALLTHROUGH}"
           echo "DEVTOOLSETSEVEN_EXTRAFLAGS=${DEVTOOLSETSEVEN_EXTRAFLAGS}"
           echo "DEVTOOLSETEIGHT_FALLTHROUGH=${DEVTOOLSETEIGHT_FALLTHROUGH}"
           echo "DEVTOOLSETEIGHT_EXTRAFLAGS=${DEVTOOLSETEIGHT_EXTRAFLAGS}"
           echo "DEVTOOLSETNINE_FALLTHROUGH=${DEVTOOLSETNINE_FALLTHROUGH}"
           echo "DEVTOOLSETNINE_EXTRAFLAGS=${DEVTOOLSETNINE_EXTRAFLAGS}"
           echo "DEVTOOLSETTEN_FALLTHROUGH=${DEVTOOLSETTEN_FALLTHROUGH}"
           echo "DEVTOOLSETTEN_EXTRAFLAGS=${DEVTOOLSETTEN_EXTRAFLAGS}"
           echo "DEVTOOLSETELEVEN_FALLTHROUGH=${DEVTOOLSETELEVEN_FALLTHROUGH}"
           echo "DEVTOOLSETELEVEN_EXTRAFLAGS=${DEVTOOLSETELEVEN_EXTRAFLAGS}"
           echo "DEVTOOLSETTWELVE_FALLTHROUGH=${DEVTOOLSETTWELVE_FALLTHROUGH}"
           echo "DEVTOOLSETTWELVE_EXTRAFLAGS=${DEVTOOLSETTWELVE_EXTRAFLAGS}"
           echo "DEVTOOLSETTHIRTEEN_FALLTHROUGH=${DEVTOOLSETTHIRTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETTHIRTEEN_EXTRAFLAGS=${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}"
           echo "DEVTOOLSETFOURTEEN_FALLTHROUGH=${DEVTOOLSETFOURTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETFOURTEEN_EXTRAFLAGS=${DEVTOOLSETFOURTEEN_EXTRAFLAGS}"
           echo "DEVTOOLSETFIFTTEEN_FALLTHROUGH=${DEVTOOLSETFIFTTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETFIFTTEEN_EXTRAFLAGS=${DEVTOOLSETFIFTTEEN_EXTRAFLAGS}"
           echo "CLANG_CCOPT=${CLANG_CCOPT}"
           echo "BROTLI_CFLAG=${BROTLI_CFLAG}"
           echo "PCRE_CCOPT=${PCRE_CCOPT}"
           echo "SET_NGXEXTRA_CCOPT=${SET_NGXEXTRA_CCOPT}"
           echo "SETBUILD_VALUE=${SETBUILD_VALUE}"
           echo "WITHCOMPAT_OPT=${WITHCOMPAT_OPT}"
           echo "NGINX_DEBUGOPT=${NGINX_DEBUGOPT}"
           echo "PCRETWO_DISABLEOPT=${PCRETWO_DISABLEOPT}"
           echo "IPVSIXOPT=${IPVSIXOPT}"
           echo "DYNAMICOPT_BEGIN=${DYNAMICOPT_BEGIN}"
           echo "STUBSTATUSOPT=${STUBSTATUSOPT}"
           echo "AUTHREQOPT=${AUTHREQOPT}"
           echo "HTTP_JSONOPT=${HTTP_JSONOPT}"
           echo "ANGIE_ACMEOPT=${ANGIE_ACMEOPT}"
           echo "SECURELINKOPT=${SECURELINKOPT}"
           echo "FLVOPT=${FLVOPT}"
           echo "MPOPT=${MPOPT}"
           echo "RTMPOPT=${RTMPOPT}"
           echo "WITHOPENSSL_OPTECHO=${WITHOPENSSL_OPTECHO}" # Used in the logged command string
           echo "WITHOPENSSL_OPT=${WITHOPENSSL_OPT}"       # Used in the executed command
           echo "VTSOPT=${VTSOPT}"
           echo "LIBATOMICOPT=${LIBATOMICOPT}"
           echo "DYNAMICOPT_MIDDLE=${DYNAMICOPT_MIDDLE}"
           echo "HIDELENGTHOPT=${HIDELENGTHOPT}"
           echo "NGX_IORING_OPT=${NGX_IORING_OPT}"
           echo "BROTLIOPT=${BROTLIOPT}"
           echo "ZSTD_NGINX_OPT=${ZSTD_NGINX_OPT}"
           echo "TESTCOOKIEOPT=${TESTCOOKIEOPT}"
           echo "DYNAMICOPT_AFTERGZIP=${DYNAMICOPT_AFTERGZIP}"
           echo "GEOIPTWOLITEOPT=${GEOIPTWOLITEOPT}"
           echo "PGSPEEDOPT=${PGSPEEDOPT}"
           echo "SUBOPT=${SUBOPT}"
           echo "ADDITIONOPT=${ADDITIONOPT}"
           echo "IMAGEFILTEROPT=${IMAGEFILTEROPT}"
           echo "GEOIPOPT=${GEOIPOPT}"
           echo "NGINX_NJSOPT=${NGINX_NJSOPT}"
           echo "STREAMGEOIPOPT=${STREAMGEOIPOPT}"
           echo "STREAMREALIPOPT=${STREAMREALIPOPT}"
           echo "STREAM_SSLPREREADOPT=${STREAM_SSLPREREADOPT}"
           echo "THREADS=${THREADS}"
           echo "STREAM=${STREAM}"
           echo "NGXSLICEOPT=${NGXSLICEOPT}"
           echo "REALIPOPT=${REALIPOPT}"
           echo "ACCESSKEYOPT=${ACCESSKEYOPT}"
           echo "HTTPCONCATOPT=${HTTPCONCATOPT}"
           echo "FANCYINDEXOPT=${FANCYINDEXOPT}"
           echo "CACHEPURGEOPT=${CACHEPURGEOPT}"
           echo "GPERFOPT=${GPERFOPT}"
           echo "WEBDAVOPT=${WEBDAVOPT}"
           echo "RUBYMODULE=${RUBYMODULE}"
           echo "DEVELKITOPT=${DEVELKITOPT}"
           echo "SETMISCOPT=${SETMISCOPT}"
           echo "ECHOOPT=${ECHOOPT}"
           echo "REDISOPT=${REDISOPT}"
           echo "HTTPREDISOPT=${HTTPREDISOPT}"
           echo "LUAOPT=${LUAOPT}"
           echo "STICKYOPT=${STICKYOPT}"
           echo "UPSTREAMOPT=${UPSTREAMOPT}"
           echo "MEMCOPT=${MEMCOPT}"
           echo "SRCCACHEOPT=${SRCCACHEOPT}"
           echo "HEADERSMOREOPT=${HEADERSMOREOPT}"
           echo "NGXPERLOPT=${NGXPERLOPT}"
           echo "NGXXSLTOPT=${NGXXSLTOPT}"
           echo "PCREJITOPT=${PCREJITOPT}"
           echo "ZLIBNG_OPT=${ZLIBNG_OPT}"
           echo "ZLIBCUSTOM_OPT=${ZLIBCUSTOM_OPT}"
           echo "SPDYOPT=${SPDYOPT}"
           echo "HTTPTWOOPT=${HTTPTWOOPT}"
           echo "NGX_HPACK_OPT=${NGX_HPACK_OPT}"
           echo "HTTP_PUSHOPT=${HTTP_PUSHOPT}"
           echo "OPENSSLOPT=${OPENSSLOPT}"
           echo "OPENSSLOPT_B=${OPENSSLOPT_B}"
           echo "LIBRESSLOPT=${LIBRESSLOPT}"
           echo "BORINGSSLOPT=${BORINGSSLOPT}"
           echo "HTTP_FINGERPRINTOPT=${HTTP_FINGERPRINTOPT}"
           echo "MODSEC_OPT=${MODSEC_OPT}"
           echo "RDNSOPT=${RDNSOPT}"
           echo "AUTHJWTOPT=${AUTHJWTOPT}"
           echo "KEYVALOPT=${KEYVALOPT}"
           echo "RATELIMITOPT=${RATELIMITOPT}"
           echo "OTELOPT=${OTELOPT}"
           echo "DYNAMICOPT_END=${DYNAMICOPT_END}"
           echo "LUAJIT_XCFLAGOPT=${LUAJIT_XCFLAGOPT}"
           echo "CENTMINLOGDIR=${CENTMINLOGDIR}"
           echo "DT=${DT}"
           echo "--- End Debugging Nginx Configure Variables ---"
           echo
           echo "./configure --with-ld-opt=\"${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}\" --with-cc-opt=\"${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}\" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPTECHO}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${HTTP_FINGERPRINTOPT} --with-openssl-opt=\"enable-ec_nistp_64_gcc_128 no-tls1_3${NGINX_KTLS_OPT}${NGINX_OPENSSLOPT_EXTRAS}\"${LIBRESSLOPT}${BORINGSSLOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT}" | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
           ./configure --with-ld-opt="${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}" --with-cc-opt="${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPT}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${HTTP_FINGERPRINTOPT} --with-openssl-opt="enable-ec_nistp_64_gcc_128 no-tls1_3${NGINX_KTLS_OPT}${NGINX_OPENSSLOPT_EXTRAS}"${LIBRESSLOPT}${BORINGSSLOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT} | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
           NGX_CONFIGURE_ERR=${PIPESTATUS[0]}
        elif [[ "$BORINGSSL_SWITCH" = [yY] ]]; then
           echo "3"
           # --- Debugging Nginx Configure Variables ---
           echo
           echo "DETECT_NGXVER=$DETECT_NGXVER"
           echo "TLSTHREEOPT=$TLSTHREEOPT"
           echo "TLSONETHREE_DETECT=$TLSONETHREE_DETECT"
           echo "OPENSSL_TLSONETHREE=$OPENSSL_TLSONETHREE"
           echo "NGINX_EXPORTLD_OPT=${NGINX_EXPORTLD_OPT}"
           echo "LD_OPENSSL11_OPT=${LD_OPENSSL11_OPT}"
           echo "QUICTLS_LD_OPT=${QUICTLS_LD_OPT}"
           echo "ZLIBCF_OPT=${ZLIBCF_OPT}"
           echo "BORINGSSL_LIBOPT=${BORINGSSL_LIBOPT}"
           echo "AWS_LC_LIBOPT=${AWS_LC_LIBOPT}"
           echo "LIBRESSL_LIBOPT=${LIBRESSL_LIBOPT}"
           echo "LIBBROTLIENC_OPT=${LIBBROTLIENC_OPT}"
           echo "ZSTD_NGINX_LIB_OPT=${ZSTD_NGINX_LIB_OPT}"
           echo "NJS_QUICKJS_LD_OPT=${NJS_QUICKJS_LD_OPT}"
           echo "LRT=${LRT}"
           echo "JEMALLOC_LD=${JEMALLOC_LD}"
           echo "MIMALLOC_LD=${MIMALLOC_LD}"
           echo "PCRE_LD=${PCRE_LD}"
           echo "LUALD_OPT=${LUALD_OPT}"
           echo "PCRE_LDOPT=${PCRE_LDOPT}"
           echo "PIE_LDOPT=${PIE_LDOPT}"
           echo "NGXEXTRA_LDGOLDCCOPT=${NGXEXTRA_LDGOLDCCOPT}"
           echo "CLANG_FLTO_LDOPT=${CLANG_FLTO_LDOPT}"
           echo "NGINX_SYMBOLIC_AS_NEEDED_OPT=${NGINX_SYMBOLIC_AS_NEEDED_OPT}"
           echo "CC_OPENSSL11_OPT=${CC_OPENSSL11_OPT}"
           echo "NGINX_DEBUG_QUIC_OPT=${NGINX_DEBUG_QUIC_OPT}"
           echo "BORINGSSLINC_OPT=${BORINGSSLINC_OPT}"
           echo "AWS_LC_INC_OPT=${AWS_LC_INC_OPT}"
           echo "LIBRESSLINC_OPT=${LIBRESSLINC_OPT}"
           echo "QUICTLS_CC_OPT=${QUICTLS_CC_OPT}"
           echo "ZLIBCFINC_OPT=${ZLIBCFINC_OPT}"
           echo "LIBBROTLIINC_OPT=${LIBBROTLIINC_OPT}"
           echo "ZSTD_NGINX_INC_OPT=${ZSTD_NGINX_INC_OPT}"
           echo "NJS_QUICKJS_INC_OPT=${NJS_QUICKJS_INC_OPT}"
           echo "MTUNEOPT=${MTUNEOPT}"
           echo "PIE_CCOPT=${PIE_CCOPT}"
           echo "GCC_OPTLEVEL=${GCC_OPTLEVEL}"
           echo "FSTACKPROTECT=${FSTACKPROTECT}"
           echo "CLANG_FLTO_OPT=${CLANG_FLTO_OPT}"
           echo "FORMATSECURITY_OPT=${FORMATSECURITY_OPT}"
           echo "LIBATOMIC_NGX_OPTS=${LIBATOMIC_NGX_OPTS}"
           echo "DEVTOOLSETSEVEN_FALLTHROUGH=${DEVTOOLSETSEVEN_FALLTHROUGH}"
           echo "DEVTOOLSETSEVEN_EXTRAFLAGS=${DEVTOOLSETSEVEN_EXTRAFLAGS}"
           echo "DEVTOOLSETEIGHT_FALLTHROUGH=${DEVTOOLSETEIGHT_FALLTHROUGH}"
           echo "DEVTOOLSETEIGHT_EXTRAFLAGS=${DEVTOOLSETEIGHT_EXTRAFLAGS}"
           echo "DEVTOOLSETNINE_FALLTHROUGH=${DEVTOOLSETNINE_FALLTHROUGH}"
           echo "DEVTOOLSETNINE_EXTRAFLAGS=${DEVTOOLSETNINE_EXTRAFLAGS}"
           echo "DEVTOOLSETTEN_FALLTHROUGH=${DEVTOOLSETTEN_FALLTHROUGH}"
           echo "DEVTOOLSETTEN_EXTRAFLAGS=${DEVTOOLSETTEN_EXTRAFLAGS}"
           echo "DEVTOOLSETELEVEN_FALLTHROUGH=${DEVTOOLSETELEVEN_FALLTHROUGH}"
           echo "DEVTOOLSETELEVEN_EXTRAFLAGS=${DEVTOOLSETELEVEN_EXTRAFLAGS}"
           echo "DEVTOOLSETTWELVE_FALLTHROUGH=${DEVTOOLSETTWELVE_FALLTHROUGH}"
           echo "DEVTOOLSETTWELVE_EXTRAFLAGS=${DEVTOOLSETTWELVE_EXTRAFLAGS}"
           echo "DEVTOOLSETTHIRTEEN_FALLTHROUGH=${DEVTOOLSETTHIRTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETTHIRTEEN_EXTRAFLAGS=${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}"
           echo "DEVTOOLSETFOURTEEN_FALLTHROUGH=${DEVTOOLSETFOURTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETFOURTEEN_EXTRAFLAGS=${DEVTOOLSETFOURTEEN_EXTRAFLAGS}"
           echo "DEVTOOLSETFIFTTEEN_FALLTHROUGH=${DEVTOOLSETFIFTTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETFIFTTEEN_EXTRAFLAGS=${DEVTOOLSETFIFTTEEN_EXTRAFLAGS}"
           echo "CLANG_CCOPT=${CLANG_CCOPT}"
           echo "BROTLI_CFLAG=${BROTLI_CFLAG}"
           echo "PCRE_CCOPT=${PCRE_CCOPT}"
           echo "SET_NGXEXTRA_CCOPT=${SET_NGXEXTRA_CCOPT}"
           echo "SETBUILD_VALUE=${SETBUILD_VALUE}"
           echo "WITHCOMPAT_OPT=${WITHCOMPAT_OPT}"
           echo "NGINX_DEBUGOPT=${NGINX_DEBUGOPT}"
           echo "PCRETWO_DISABLEOPT=${PCRETWO_DISABLEOPT}"
           echo "IPVSIXOPT=${IPVSIXOPT}"
           echo "DYNAMICOPT_BEGIN=${DYNAMICOPT_BEGIN}"
           echo "STUBSTATUSOPT=${STUBSTATUSOPT}"
           echo "AUTHREQOPT=${AUTHREQOPT}"
           echo "HTTP_JSONOPT=${HTTP_JSONOPT}"
           echo "ANGIE_ACMEOPT=${ANGIE_ACMEOPT}"
           echo "SECURELINKOPT=${SECURELINKOPT}"
           echo "FLVOPT=${FLVOPT}"
           echo "MPOPT=${MPOPT}"
           echo "RTMPOPT=${RTMPOPT}"
           echo "WITHOPENSSL_OPTECHO=${WITHOPENSSL_OPTECHO}" # Used in the logged command string
           echo "WITHOPENSSL_OPT=${WITHOPENSSL_OPT}"       # Used in the executed command
           echo "VTSOPT=${VTSOPT}"
           echo "LIBATOMICOPT=${LIBATOMICOPT}"
           echo "DYNAMICOPT_MIDDLE=${DYNAMICOPT_MIDDLE}"
           echo "HIDELENGTHOPT=${HIDELENGTHOPT}"
           echo "NGX_IORING_OPT=${NGX_IORING_OPT}"
           echo "BROTLIOPT=${BROTLIOPT}"
           echo "ZSTD_NGINX_OPT=${ZSTD_NGINX_OPT}"
           echo "TESTCOOKIEOPT=${TESTCOOKIEOPT}"
           echo "DYNAMICOPT_AFTERGZIP=${DYNAMICOPT_AFTERGZIP}"
           echo "GEOIPTWOLITEOPT=${GEOIPTWOLITEOPT}"
           echo "PGSPEEDOPT=${PGSPEEDOPT}"
           echo "SUBOPT=${SUBOPT}"
           echo "ADDITIONOPT=${ADDITIONOPT}"
           echo "IMAGEFILTEROPT=${IMAGEFILTEROPT}"
           echo "GEOIPOPT=${GEOIPOPT}"
           echo "NGINX_NJSOPT=${NGINX_NJSOPT}"
           echo "STREAMGEOIPOPT=${STREAMGEOIPOPT}"
           echo "STREAMREALIPOPT=${STREAMREALIPOPT}"
           echo "STREAM_SSLPREREADOPT=${STREAM_SSLPREREADOPT}"
           echo "THREADS=${THREADS}"
           echo "STREAM=${STREAM}"
           echo "NGXSLICEOPT=${NGXSLICEOPT}"
           echo "REALIPOPT=${REALIPOPT}"
           echo "ACCESSKEYOPT=${ACCESSKEYOPT}"
           echo "HTTPCONCATOPT=${HTTPCONCATOPT}"
           echo "FANCYINDEXOPT=${FANCYINDEXOPT}"
           echo "CACHEPURGEOPT=${CACHEPURGEOPT}"
           echo "GPERFOPT=${GPERFOPT}"
           echo "WEBDAVOPT=${WEBDAVOPT}"
           echo "RUBYMODULE=${RUBYMODULE}"
           echo "DEVELKITOPT=${DEVELKITOPT}"
           echo "SETMISCOPT=${SETMISCOPT}"
           echo "ECHOOPT=${ECHOOPT}"
           echo "REDISOPT=${REDISOPT}"
           echo "HTTPREDISOPT=${HTTPREDISOPT}"
           echo "LUAOPT=${LUAOPT}"
           echo "STICKYOPT=${STICKYOPT}"
           echo "UPSTREAMOPT=${UPSTREAMOPT}"
           echo "MEMCOPT=${MEMCOPT}"
           echo "SRCCACHEOPT=${SRCCACHEOPT}"
           echo "HEADERSMOREOPT=${HEADERSMOREOPT}"
           echo "NGXPERLOPT=${NGXPERLOPT}"
           echo "NGXXSLTOPT=${NGXXSLTOPT}"
           echo "PCREJITOPT=${PCREJITOPT}"
           echo "ZLIBNG_OPT=${ZLIBNG_OPT}"
           echo "ZLIBCUSTOM_OPT=${ZLIBCUSTOM_OPT}"
           echo "SPDYOPT=${SPDYOPT}"
           echo "HTTPTWOOPT=${HTTPTWOOPT}"
           echo "NGX_HPACK_OPT=${NGX_HPACK_OPT}"
           echo "HTTP_PUSHOPT=${HTTP_PUSHOPT}"
           echo "OPENSSLOPT=${OPENSSLOPT}"
           echo "OPENSSLOPT_B=${OPENSSLOPT_B}"
           echo "LIBRESSLOPT=${LIBRESSLOPT}"
           echo "BORINGSSLOPT=${BORINGSSLOPT}"
           echo "HTTP_FINGERPRINTOPT=${HTTP_FINGERPRINTOPT}"
           echo "MODSEC_OPT=${MODSEC_OPT}"
           echo "RDNSOPT=${RDNSOPT}"
           echo "AUTHJWTOPT=${AUTHJWTOPT}"
           echo "KEYVALOPT=${KEYVALOPT}"
           echo "RATELIMITOPT=${RATELIMITOPT}"
           echo "OTELOPT=${OTELOPT}"
           echo "DYNAMICOPT_END=${DYNAMICOPT_END}"
           echo "LUAJIT_XCFLAGOPT=${LUAJIT_XCFLAGOPT}"
           echo "CENTMINLOGDIR=${CENTMINLOGDIR}"
           echo "DT=${DT}"
           echo "--- End Debugging Nginx Configure Variables ---"
           echo
           echo "./configure --with-ld-opt=\"${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}\" --with-cc-opt=\"${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}\" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPTECHO}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${OPENSSLOPT_B}${LIBRESSLOPT}${BORINGSSLOPT}${HTTP_FINGERPRINTOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT}" | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
           ./configure --with-ld-opt="${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}" --with-cc-opt="${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPT}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${OPENSSLOPT_B}${LIBRESSLOPT}${BORINGSSLOPT}${HTTP_FINGERPRINTOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT} | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
           NGX_CONFIGURE_ERR=${PIPESTATUS[0]}
        else
           echo "4"
           # --- Debugging Nginx Configure Variables ---
           echo
           echo "DETECT_NGXVER=$DETECT_NGXVER"
           echo "TLSTHREEOPT=$TLSTHREEOPT"
           echo "TLSONETHREE_DETECT=$TLSONETHREE_DETECT"
           echo "OPENSSL_TLSONETHREE=$OPENSSL_TLSONETHREE"
           echo "NGINX_EXPORTLD_OPT=${NGINX_EXPORTLD_OPT}"
           echo "LD_OPENSSL11_OPT=${LD_OPENSSL11_OPT}"
           echo "QUICTLS_LD_OPT=${QUICTLS_LD_OPT}"
           echo "ZLIBCF_OPT=${ZLIBCF_OPT}"
           echo "BORINGSSL_LIBOPT=${BORINGSSL_LIBOPT}"
           echo "AWS_LC_LIBOPT=${AWS_LC_LIBOPT}"
           echo "LIBRESSL_LIBOPT=${LIBRESSL_LIBOPT}"
           echo "LIBBROTLIENC_OPT=${LIBBROTLIENC_OPT}"
           echo "ZSTD_NGINX_LIB_OPT=${ZSTD_NGINX_LIB_OPT}"
           echo "NJS_QUICKJS_LD_OPT=${NJS_QUICKJS_LD_OPT}"
           echo "LRT=${LRT}"
           echo "JEMALLOC_LD=${JEMALLOC_LD}"
           echo "MIMALLOC_LD=${MIMALLOC_LD}"
           echo "PCRE_LD=${PCRE_LD}"
           echo "LUALD_OPT=${LUALD_OPT}"
           echo "PCRE_LDOPT=${PCRE_LDOPT}"
           echo "PIE_LDOPT=${PIE_LDOPT}"
           echo "NGXEXTRA_LDGOLDCCOPT=${NGXEXTRA_LDGOLDCCOPT}"
           echo "CLANG_FLTO_LDOPT=${CLANG_FLTO_LDOPT}"
           echo "NGINX_SYMBOLIC_AS_NEEDED_OPT=${NGINX_SYMBOLIC_AS_NEEDED_OPT}"
           echo "CC_OPENSSL11_OPT=${CC_OPENSSL11_OPT}"
           echo "NGINX_DEBUG_QUIC_OPT=${NGINX_DEBUG_QUIC_OPT}"
           echo "BORINGSSLINC_OPT=${BORINGSSLINC_OPT}"
           echo "AWS_LC_INC_OPT=${AWS_LC_INC_OPT}"
           echo "LIBRESSLINC_OPT=${LIBRESSLINC_OPT}"
           echo "QUICTLS_CC_OPT=${QUICTLS_CC_OPT}"
           echo "ZLIBCFINC_OPT=${ZLIBCFINC_OPT}"
           echo "LIBBROTLIINC_OPT=${LIBBROTLIINC_OPT}"
           echo "ZSTD_NGINX_INC_OPT=${ZSTD_NGINX_INC_OPT}"
           echo "NJS_QUICKJS_INC_OPT=${NJS_QUICKJS_INC_OPT}"
           echo "MTUNEOPT=${MTUNEOPT}"
           echo "PIE_CCOPT=${PIE_CCOPT}"
           echo "GCC_OPTLEVEL=${GCC_OPTLEVEL}"
           echo "FSTACKPROTECT=${FSTACKPROTECT}"
           echo "CLANG_FLTO_OPT=${CLANG_FLTO_OPT}"
           echo "FORMATSECURITY_OPT=${FORMATSECURITY_OPT}"
           echo "LIBATOMIC_NGX_OPTS=${LIBATOMIC_NGX_OPTS}"
           echo "DEVTOOLSETSEVEN_FALLTHROUGH=${DEVTOOLSETSEVEN_FALLTHROUGH}"
           echo "DEVTOOLSETSEVEN_EXTRAFLAGS=${DEVTOOLSETSEVEN_EXTRAFLAGS}"
           echo "DEVTOOLSETEIGHT_FALLTHROUGH=${DEVTOOLSETEIGHT_FALLTHROUGH}"
           echo "DEVTOOLSETEIGHT_EXTRAFLAGS=${DEVTOOLSETEIGHT_EXTRAFLAGS}"
           echo "DEVTOOLSETNINE_FALLTHROUGH=${DEVTOOLSETNINE_FALLTHROUGH}"
           echo "DEVTOOLSETNINE_EXTRAFLAGS=${DEVTOOLSETNINE_EXTRAFLAGS}"
           echo "DEVTOOLSETTEN_FALLTHROUGH=${DEVTOOLSETTEN_FALLTHROUGH}"
           echo "DEVTOOLSETTEN_EXTRAFLAGS=${DEVTOOLSETTEN_EXTRAFLAGS}"
           echo "DEVTOOLSETELEVEN_FALLTHROUGH=${DEVTOOLSETELEVEN_FALLTHROUGH}"
           echo "DEVTOOLSETELEVEN_EXTRAFLAGS=${DEVTOOLSETELEVEN_EXTRAFLAGS}"
           echo "DEVTOOLSETTWELVE_FALLTHROUGH=${DEVTOOLSETTWELVE_FALLTHROUGH}"
           echo "DEVTOOLSETTWELVE_EXTRAFLAGS=${DEVTOOLSETTWELVE_EXTRAFLAGS}"
           echo "DEVTOOLSETTHIRTEEN_FALLTHROUGH=${DEVTOOLSETTHIRTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETTHIRTEEN_EXTRAFLAGS=${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}"
           echo "DEVTOOLSETFOURTEEN_FALLTHROUGH=${DEVTOOLSETFOURTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETFOURTEEN_EXTRAFLAGS=${DEVTOOLSETFOURTEEN_EXTRAFLAGS}"
           echo "DEVTOOLSETFIFTTEEN_FALLTHROUGH=${DEVTOOLSETFIFTTEEN_FALLTHROUGH}"
           echo "DEVTOOLSETFIFTTEEN_EXTRAFLAGS=${DEVTOOLSETFIFTTEEN_EXTRAFLAGS}"
           echo "CLANG_CCOPT=${CLANG_CCOPT}"
           echo "BROTLI_CFLAG=${BROTLI_CFLAG}"
           echo "PCRE_CCOPT=${PCRE_CCOPT}"
           echo "SET_NGXEXTRA_CCOPT=${SET_NGXEXTRA_CCOPT}"
           echo "SETBUILD_VALUE=${SETBUILD_VALUE}"
           echo "WITHCOMPAT_OPT=${WITHCOMPAT_OPT}"
           echo "NGINX_DEBUGOPT=${NGINX_DEBUGOPT}"
           echo "PCRETWO_DISABLEOPT=${PCRETWO_DISABLEOPT}"
           echo "IPVSIXOPT=${IPVSIXOPT}"
           echo "DYNAMICOPT_BEGIN=${DYNAMICOPT_BEGIN}"
           echo "STUBSTATUSOPT=${STUBSTATUSOPT}"
           echo "AUTHREQOPT=${AUTHREQOPT}"
           echo "HTTP_JSONOPT=${HTTP_JSONOPT}"
           echo "ANGIE_ACMEOPT=${ANGIE_ACMEOPT}"
           echo "SECURELINKOPT=${SECURELINKOPT}"
           echo "FLVOPT=${FLVOPT}"
           echo "MPOPT=${MPOPT}"
           echo "RTMPOPT=${RTMPOPT}"
           echo "WITHOPENSSL_OPTECHO=${WITHOPENSSL_OPTECHO}" # Used in the logged command string
           echo "WITHOPENSSL_OPT=${WITHOPENSSL_OPT}"       # Used in the executed command
           echo "VTSOPT=${VTSOPT}"
           echo "LIBATOMICOPT=${LIBATOMICOPT}"
           echo "DYNAMICOPT_MIDDLE=${DYNAMICOPT_MIDDLE}"
           echo "HIDELENGTHOPT=${HIDELENGTHOPT}"
           echo "NGX_IORING_OPT=${NGX_IORING_OPT}"
           echo "BROTLIOPT=${BROTLIOPT}"
           echo "ZSTD_NGINX_OPT=${ZSTD_NGINX_OPT}"
           echo "TESTCOOKIEOPT=${TESTCOOKIEOPT}"
           echo "DYNAMICOPT_AFTERGZIP=${DYNAMICOPT_AFTERGZIP}"
           echo "GEOIPTWOLITEOPT=${GEOIPTWOLITEOPT}"
           echo "PGSPEEDOPT=${PGSPEEDOPT}"
           echo "SUBOPT=${SUBOPT}"
           echo "ADDITIONOPT=${ADDITIONOPT}"
           echo "IMAGEFILTEROPT=${IMAGEFILTEROPT}"
           echo "GEOIPOPT=${GEOIPOPT}"
           echo "NGINX_NJSOPT=${NGINX_NJSOPT}"
           echo "STREAMGEOIPOPT=${STREAMGEOIPOPT}"
           echo "STREAMREALIPOPT=${STREAMREALIPOPT}"
           echo "STREAM_SSLPREREADOPT=${STREAM_SSLPREREADOPT}"
           echo "THREADS=${THREADS}"
           echo "STREAM=${STREAM}"
           echo "NGXSLICEOPT=${NGXSLICEOPT}"
           echo "REALIPOPT=${REALIPOPT}"
           echo "ACCESSKEYOPT=${ACCESSKEYOPT}"
           echo "HTTPCONCATOPT=${HTTPCONCATOPT}"
           echo "FANCYINDEXOPT=${FANCYINDEXOPT}"
           echo "CACHEPURGEOPT=${CACHEPURGEOPT}"
           echo "GPERFOPT=${GPERFOPT}"
           echo "WEBDAVOPT=${WEBDAVOPT}"
           echo "RUBYMODULE=${RUBYMODULE}"
           echo "DEVELKITOPT=${DEVELKITOPT}"
           echo "SETMISCOPT=${SETMISCOPT}"
           echo "ECHOOPT=${ECHOOPT}"
           echo "REDISOPT=${REDISOPT}"
           echo "HTTPREDISOPT=${HTTPREDISOPT}"
           echo "LUAOPT=${LUAOPT}"
           echo "STICKYOPT=${STICKYOPT}"
           echo "UPSTREAMOPT=${UPSTREAMOPT}"
           echo "MEMCOPT=${MEMCOPT}"
           echo "SRCCACHEOPT=${SRCCACHEOPT}"
           echo "HEADERSMOREOPT=${HEADERSMOREOPT}"
           echo "NGXPERLOPT=${NGXPERLOPT}"
           echo "NGXXSLTOPT=${NGXXSLTOPT}"
           echo "PCREJITOPT=${PCREJITOPT}"
           echo "ZLIBNG_OPT=${ZLIBNG_OPT}"
           echo "ZLIBCUSTOM_OPT=${ZLIBCUSTOM_OPT}"
           echo "SPDYOPT=${SPDYOPT}"
           echo "HTTPTWOOPT=${HTTPTWOOPT}"
           echo "NGX_HPACK_OPT=${NGX_HPACK_OPT}"
           echo "HTTP_PUSHOPT=${HTTP_PUSHOPT}"
           echo "OPENSSLOPT=${OPENSSLOPT}"
           echo "OPENSSLOPT_B=${OPENSSLOPT_B}"
           echo "LIBRESSLOPT=${LIBRESSLOPT}"
           echo "BORINGSSLOPT=${BORINGSSLOPT}"
           echo "HTTP_FINGERPRINTOPT=${HTTP_FINGERPRINTOPT}"
           echo "MODSEC_OPT=${MODSEC_OPT}"
           echo "RDNSOPT=${RDNSOPT}"
           echo "AUTHJWTOPT=${AUTHJWTOPT}"
           echo "KEYVALOPT=${KEYVALOPT}"
           echo "RATELIMITOPT=${RATELIMITOPT}"
           echo "OTELOPT=${OTELOPT}"
           echo "DYNAMICOPT_END=${DYNAMICOPT_END}"
           echo "LUAJIT_XCFLAGOPT=${LUAJIT_XCFLAGOPT}"
           echo "CENTMINLOGDIR=${CENTMINLOGDIR}"
           echo "DT=${DT}"
           echo "--- End Debugging Nginx Configure Variables ---"
           echo
           echo "./configure --with-ld-opt=\"${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}\" --with-cc-opt=\"${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}\" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPTECHO}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${OPENSSLOPT_B}${LIBRESSLOPT}${BORINGSSLOPT}${HTTP_FINGERPRINTOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT}" | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
           ./configure --with-ld-opt="${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}" --with-cc-opt="${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPT}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${OPENSSLOPT_B}${LIBRESSLOPT}${BORINGSSLOPT}${HTTP_FINGERPRINTOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT} | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
           NGX_CONFIGURE_ERR=${PIPESTATUS[0]}
        fi # TLSTHREEOPT=y
      else
        pwd
        echo
        echo "DETECT_NGXVER=$DETECT_NGXVER"
        echo "TLSTHREEOPT=$TLSTHREEOPT"
        echo "OPENSSL_TLSONETHREE=$OPENSSL_TLSONETHREE"
        echo "NGX_LDGOLD=$NGX_LDGOLD"
        echo "NGX_LDMOLD=$NGX_LDMOLD"
        echo "NGINX_OPENSSLOPT_EXTRAS=$NGINX_OPENSSLOPT_EXTRAS"
        echo "NGINXOPENSSL_FATLTO_OBJECTS=$NGINXOPENSSL_FATLTO_OBJECTS"
        echo "NGINXOPENSSL_NOFATLTO_OBJECTS=$NGINXOPENSSL_NOFATLTO_OBJECTS"
        echo "OPENSSL_VERSION=$OPENSSL_VERSION"
        echo "OPENSSL_SYSTEM_USE=$OPENSSL_SYSTEM_USE"
        echo "HTTPTWOOPT=$HTTPTWOOPT"
        echo "NGINX_ZSTD=$NGINX_ZSTD"
        echo "ZSTD_NGINX_OPT=$ZSTD_NGINX_OPT"
        echo "CLANG_FLTO_OPT=$CLANG_FLTO_OPT"
        echo
        echo "nginx configure options (alternate ordering):"
        echo "5"
        echo "./configure --with-ld-opt=\"${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}\" --with-cc-opt=\"${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}\" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPTECHO}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${HTTP_FINGERPRINTOPT} --with-openssl-opt=\"enable-ec_nistp_64_gcc_128 enable-tls1_3${NGINX_KTLS_OPT}${NGINX_OPENSSLOPT_EXTRAS}\"${LIBRESSLOPT}${BORINGSSLOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT}" | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
      ./configure --with-ld-opt="${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}" --with-cc-opt="${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${DYNAMICOPT_BEGIN}${STUBSTATUSOPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${WITHOPENSSL_OPT}${VTSOPT}${LIBATOMICOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${NGXSLICEOPT}${REALIPOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${MEMCOPT}${SRCCACHEOPT}${HEADERSMOREOPT}${NGXPERLOPT}${NGXXSLTOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT} --with-http_ssl_module${SPDYOPT}${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${OPENSSLOPT}${HTTP_FINGERPRINTOPT} --with-openssl-opt="enable-ec_nistp_64_gcc_128 enable-tls1_3${NGINX_KTLS_OPT}${NGINX_OPENSSLOPT_EXTRAS}"${LIBRESSLOPT}${BORINGSSLOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT} | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
      NGX_CONFIGURE_ERR=${PIPESTATUS[0]}
      fi
    else
      if [[ "$asknginxipv" = [yY] || "$NGINX_IPV" = [yY] ]]; then
          pwd
          echo "nginx configure options:"
          echo "6"
          echo "./configure --with-ld-opt=\"${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}\" --with-cc-opt=\"${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}\" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN} --with-http_ssl_module${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${STUBSTATUSOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${REALIPOPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${WITHOPENSSL_OPTECHO}${FANCYINDEXOPT}${CACHEPURGEOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${MEMCOPT}${SRCCACHEOPT}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${VTSOPT}${HEADERSMOREOPT}${OPENSSLOPT}${OPENSSLOPT_B}${LIBRESSLOPT}${BORINGSSLOPT}${HTTP_FINGERPRINTOPT}${LIBATOMICOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT}${SPDYOPT}${NGXPERLOPT}${NGXXSLTOPT}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT}" | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
      ./configure --with-ld-opt="${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}" --with-cc-opt="${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${IPVSIXOPT}${DYNAMICOPT_BEGIN} --with-http_ssl_module${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${STUBSTATUSOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${REALIPOPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${WITHOPENSSL_OPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${MEMCOPT}${SRCCACHEOPT}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${VTSOPT}${HEADERSMOREOPT}${OPENSSLOPT}${OPENSSLOPT_B}${LIBRESSLOPT}${BORINGSSLOPT}${HTTP_FINGERPRINTOPT}${LIBATOMICOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT}${SPDYOPT}${NGXPERLOPT}${NGXXSLTOPT}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT} | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
      NGX_CONFIGURE_ERR=${PIPESTATUS[0]}
      else
        pwd
        echo "nginx configure options:"
        echo "7"
        echo "./configure --with-ld-opt=\"${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}\" --with-cc-opt=\"${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}\" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${DYNAMICOPT_BEGIN} --with-http_ssl_module${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${STUBSTATUSOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${REALIPOPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${WITHOPENSSL_OPTECHO}${FANCYINDEXOPT}${CACHEPURGEOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${MEMCOPT}${SRCCACHEOPT}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${VTSOPT}${HEADERSMOREOPT}${OPENSSLOPT}${OPENSSLOPT_B}${LIBRESSLOPT}${BORINGSSLOPT}${HTTP_FINGERPRINTOPT}${LIBATOMICOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT}${SPDYOPT}${NGXPERLOPT}${NGXXSLTOPT}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT}" | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
      ./configure --with-ld-opt="${NGINX_EXPORTLD_OPT}${LD_OPENSSL11_OPT}${QUICTLS_LD_OPT}${ZLIBCF_OPT}${BORINGSSL_LIBOPT}${AWS_LC_LIBOPT}${LIBRESSL_LIBOPT}${LIBBROTLIENC_OPT}${ZSTD_NGINX_LIB_OPT}${NJS_QUICKJS_LD_OPT}${LRT}${JEMALLOC_LD}${MIMALLOC_LD}${PCRE_LD} -Wl,-z,relro,-z,now ${LUALD_OPT}${PCRE_LDOPT}${PIE_LDOPT}${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_LDOPT}${NGINX_SYMBOLIC_AS_NEEDED_OPT}" --with-cc-opt="${CC_OPENSSL11_OPT}${NGINX_DEBUG_QUIC_OPT}${BORINGSSLINC_OPT}${AWS_LC_INC_OPT}${LIBRESSLINC_OPT}${QUICTLS_CC_OPT}${ZLIBCFINC_OPT}${LIBBROTLIINC_OPT}${ZSTD_NGINX_INC_OPT}${NJS_QUICKJS_INC_OPT}${MTUNEOPT}${PIE_CCOPT}-g$GCC_OPTLEVEL $FSTACKPROTECT${NGXEXTRA_LDGOLDCCOPT}${CLANG_FLTO_OPT} --param=ssp-buffer-size=4${FORMATSECURITY_OPT}${LIBATOMIC_NGX_OPTS}${DEVTOOLSETSEVEN_FALLTHROUGH}${DEVTOOLSETSEVEN_EXTRAFLAGS}${DEVTOOLSETEIGHT_FALLTHROUGH}${DEVTOOLSETEIGHT_EXTRAFLAGS}${DEVTOOLSETNINE_FALLTHROUGH}${DEVTOOLSETNINE_EXTRAFLAGS}${DEVTOOLSETTEN_FALLTHROUGH}${DEVTOOLSETTEN_EXTRAFLAGS}${DEVTOOLSETELEVEN_FALLTHROUGH}${DEVTOOLSETELEVEN_EXTRAFLAGS}${DEVTOOLSETTWELVE_FALLTHROUGH}${DEVTOOLSETTWELVE_EXTRAFLAGS}${DEVTOOLSETTHIRTEEN_FALLTHROUGH}${DEVTOOLSETTHIRTEEN_EXTRAFLAGS}${DEVTOOLSETFOURTEEN_FALLTHROUGH}${DEVTOOLSETFOURTEEN_EXTRAFLAGS}${DEVTOOLSETFIFTTEEN_FALLTHROUGH}${DEVTOOLSETFIFTTEEN_EXTRAFLAGS} -Wp,-D_FORTIFY_SOURCE=2${CLANG_CCOPT}${BROTLI_CFLAG}${PCRE_CCOPT}${SET_NGXEXTRA_CCOPT}" --prefix=/usr/local/nginx --sbin-path=/usr/local/sbin/nginx --conf-path=/usr/local/nginx/conf/nginx.conf --build=${SETBUILD_VALUE}${WITHCOMPAT_OPT}${NGINX_DEBUGOPT}${PCRETWO_DISABLEOPT}${DYNAMICOPT_BEGIN} --with-http_ssl_module${HTTPTWOOPT}${NGX_HPACK_OPT}${HTTP_PUSHOPT}${DYNAMICOPT_MIDDLE} --with-http_gzip_static_module${HIDELENGTHOPT}${NGX_IORING_OPT}${BROTLIOPT}${ZSTD_NGINX_OPT}${TESTCOOKIEOPT}${DYNAMICOPT_AFTERGZIP}${STUBSTATUSOPT}${SUBOPT}${ADDITIONOPT}${IMAGEFILTEROPT}${AUTHREQOPT}${HTTP_JSONOPT}${ANGIE_ACMEOPT}${SECURELINKOPT}${FLVOPT}${MPOPT}${RTMPOPT}${REALIPOPT}${GEOIPOPT}${NGINX_NJSOPT}${STREAMGEOIPOPT}${STREAMREALIPOPT}${STREAM_SSLPREREADOPT}${THREADS}${STREAM}${WITHOPENSSL_OPT}${FANCYINDEXOPT}${CACHEPURGEOPT}${ACCESSKEYOPT}${HTTPCONCATOPT}${GPERFOPT}${WEBDAVOPT}${RUBYMODULE}${MEMCOPT}${SRCCACHEOPT}${DEVELKITOPT}${SETMISCOPT}${ECHOOPT}${REDISOPT}${HTTPREDISOPT}${LUAOPT}${STICKYOPT}${UPSTREAMOPT}${VTSOPT}${HEADERSMOREOPT}${OPENSSLOPT}${OPENSSLOPT_B}${LIBRESSLOPT}${BORINGSSLOPT}${HTTP_FINGERPRINTOPT}${LIBATOMICOPT}${PCREJITOPT}${ZLIBNG_OPT}${ZLIBCUSTOM_OPT}${SPDYOPT}${NGXPERLOPT}${NGXXSLTOPT}${GEOIPTWOLITEOPT}${PGSPEEDOPT}${MODSEC_OPT}${RDNSOPT}${AUTHJWTOPT}${KEYVALOPT}${RATELIMITOPT}${OTELOPT}${DYNAMICOPT_END}${LUAJIT_XCFLAGOPT} | tee -a "${CENTMINLOGDIR}/nginx-configure-${DT}.log"
      NGX_CONFIGURE_ERR=${PIPESTATUS[0]}
      fi
  fi # NGXMODULE_ALTORDER
  if [[ "$NGINX_NJS" = [yY] && "$NGINX_NJS_QUICKJS" = [yY] && "${NGX_CONFIGURE_ERR:-0}" -eq '0' ]]; then
    # njs leaves QuickJS out without an error when it cannot find or link it,
    # so a vhost with 'js_engine qjs;' would fail nginx -t after the upgrade.
    # Stop here instead, before make install replaces the running nginx
    if grep -Eq '^#define NJS_HAVE_QUICKJS[[:space:]]' objs/ngx_auto_config.h 2>/dev/null; then
      cecho "njs QuickJS engine enabled, 'js_engine qjs;' is available" $boldgreen
    else
      cecho "Error: NGINX_NJS_QUICKJS='y' but njs did not detect QuickJS, see objs/autoconf.err" $boldyellow
      cecho "Error: set NGINX_NJS_QUICKJS='n' to build njs with only its default njs engine" $boldyellow
      NGX_CONFIGURE_ERR=1
    fi
  fi
  if [[ -n "$OTELOPT" && "${NGX_CONFIGURE_ERR:-0}" -eq '0' && -f objs/Makefile ]]; then
    # nginx-otel builds ngx_otel_module.so with cmake (its config.make adds it
    # to 'make modules') instead of auto/module, so nginx's 'make install' does
    # not install it. Add that step the way auto/install does for dynamic modules
    {
      echo
      echo 'install: ngx_otel_module_install'
      echo
      echo 'ngx_otel_module_install: build'
      printf '\t%s\n' \
        "test -d '\$(DESTDIR)/usr/local/nginx/modules' || mkdir -p '\$(DESTDIR)/usr/local/nginx/modules'" \
        "test ! -f '\$(DESTDIR)/usr/local/nginx/modules/ngx_otel_module.so' || mv '\$(DESTDIR)/usr/local/nginx/modules/ngx_otel_module.so' '\$(DESTDIR)/usr/local/nginx/modules/ngx_otel_module.so.old'" \
        "cp objs/ngx_otel_module.so '\$(DESTDIR)/usr/local/nginx/modules/ngx_otel_module.so'"
      echo
      echo '.PHONY: ngx_otel_module_install'
    } >> objs/Makefile
  fi
fi # FPM_NGINX_RPM
  sar_call
  return "${NGX_CONFIGURE_ERR:-0}"

}
