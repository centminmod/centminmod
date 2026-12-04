# Post-Quantum TLS for Centmin Mod Nginx behind Cloudflare

> **Status (2026-12-02):** the `NGINX_PQ_GROUPS` setting (Step 3, EL9 option A) and
> `nginx_crypto_check.sh pq` (Step 1) are new in Centmin Mod 141.00beta01: run `cmupdate` first.
> EL9 option B has not yet been tested by Centmin Mod, and a Cloudflare to origin post-quantum
> connection has not yet been observed in Centmin Mod's own tests (the zone setting in Step 4 was
> only just turned on there).

Post-quantum key exchange protects HTTPS traffic recorded today from being decrypted later by a
quantum computer ("harvest now, decrypt later"). Cloudflare already uses it between visitors'
browsers and Cloudflare. This guide covers the other leg: the connection from Cloudflare to your
Centmin Mod nginx origin server.

It replaces the October 2023 blog post
[How to enable Cloudflare Post-Quantum X25519Kyber768 key exchange support in Centmin Mod Nginx](https://blog.centminmod.com/2023/10/03/2860/how-to-enable-cloudflare-post-quantum-x25519kyber768-key-exchange-support-in-centmin-mod-nginx/),
which switched nginx to BoringSSL for the draft `X25519Kyber768Draft00` group. Most of that is
no longer needed, and settings from that post now break nginx (Step 2).

## Overview

```
visitor ──TLS 1.3, X25519MLKEM768──▶ Cloudflare edge ──TLS 1.3, post-quantum hybrid──▶ nginx origin
          (on by default)                                (this guide)
```

**What changed since 2023:**
- The draft `X25519Kyber768Draft00` group is gone. Cloudflare, browsers, OpenSSL, AWS-LC and
  BoringSSL now use the standard hybrid `X25519MLKEM768` (X25519 combined with ML-KEM-768).
- You no longer need BoringSSL. A TLS library with post-quantum key exchange enabled is enough:
  the system OpenSSL 3.5 on EL10.1+, the same on EL9.7+ once the groups are enabled, or AWS-LC.
- Cloudflare chooses the origin key exchange for you with **Automatic key exchange**. The old
  "post-quantum preferred" setting no longer does anything.

## Requirements

| OS | Centmin Mod nginx default TLS library | Post-quantum to origin |
| --- | --- | --- |
| EL10.1+ (AlmaLinux / Rocky Linux 10) | System OpenSSL 3.5 | Yes, out of the box |
| EL10.0 | System OpenSSL 3.2 | No: update the OS (`dnf update`; new installs do this first), or use AWS-LC |
| EL9.7+ (AlmaLinux / Rocky Linux 9) | System OpenSSL 3.5 | Yes, after Step 3 |
| EL9 before 9.7 | System OpenSSL 3.0 / 3.2 | No: update the OS to 9.7+, or use AWS-LC |
| EL8 (AlmaLinux / Rocky Linux 8) | System OpenSSL 1.1.1 | With AWS-LC (Step 3) |

Tested by Centmin Mod with nginx 1.31.10 on AlmaLinux 10.3 and 9.9 (system OpenSSL), and with
AWS-LC 5.15.0, the version menu option 4 builds, on AlmaLinux 8.10, 9.9 and 10.3. Rocky Linux
should behave the same but was not tested.

The table assumes the default library. These nginx builds have **no** post-quantum key exchange
on any OS: quicTLS (`NGINX_QUIC_SUPPORT='y'`) and a source-built OpenSSL 1.1.1
(`OPENSSL_SYSTEM_USE='n'` with the default `OPENSSL_VERSION='1.1.1w'`). LibreSSL 4.3.x
(`LIBRESSL_SWITCH='y'`) and a source-built OpenSSL 3.5 have not been tested. AWS-LC
(`AWS_LC_SWITCH='y'`) has it, and takes priority over quicTLS.

You also need:
- the site proxied through Cloudflare (orange cloud) with SSL/TLS mode **Full**, **Full (strict)**
  or **Strict (SSL-Only Origin Pull)**. Flexible mode does not use TLS to the origin;
- TLS 1.3 on the origin. Centmin Mod's default `ssl_protocols TLSv1.2 TLSv1.3;` has it;
- `ssl_prefer_server_ciphers on;` in each HTTPS vhost if nginx uses AWS-LC, so that clients
  sending an X25519 key share first are moved onto post-quantum. Centmin Mod's vhost templates set
  it.

AWS-LC's default key exchange list includes `X25519MLKEM768` and the common classical groups, but
not X448, P-521 or the `ffdhe` groups that the EL9 recipe below keeps. That only matters for
unusual clients.

Lua users (`ORESTY_LUANGINX='y'`, off by default): Lua modules build with AWS-LC (tested with
AWS-LC 5.15.0 on AlmaLinux 9.9), but `ssl_client_hello_by_lua*` server-name and extension calls
are not supported with AWS-LC. Test on a staging server first.

Sites reached through Cloudflare Tunnel (`cloudflared`) are not covered: the tunnel has its own
connection to Cloudflare, with its own post-quantum settings.

## Step 1: Check your server

For a quick local report (TLS library, crypto policy, FIPS mode, the `NGINX_PQ_GROUPS` line and
any `ssl_ecdh_curve` or `ssl_conf_command` settings nginx loads, and on EL10 whether HTTPS sites
get post-quantum key exchange), run:

```bash
/usr/local/src/centminmod/tools/nginx_crypto_check.sh pq
```

Or check by hand. See which TLS library nginx runs with:

```bash
/usr/local/sbin/nginx -V 2>&1 | grep -E -o 'built with.*|running with[^)]*|--with-openssl=[^ ]*'
```

When a `running with` part is shown, it is the library nginx loads; otherwise read `built with`.
- `OpenSSL 3.5.x` and no `--with-openssl=` means the system OpenSSL 3.5.
- `OpenSSL` with `--with-openssl=...` means a source-built OpenSSL.
- `LibreSSL` means LibreSSL (its builds also show `--with-openssl=...`).
- `AWS-LC` means AWS-LC.

This describes the installed binary. If the OS was updated since nginx last started (for example
from EL9.6 to 9.7, or EL10.0 to 10.1), restart nginx (`ngxrestart`, not a reload) so the running
server loads the new library too.

Then test a site directly on the origin, not through Cloudflare. Use an OpenSSL 3.5 or newer
client: the system `openssl` on EL9.7+ and EL10.1+, or a recent OpenSSL on another machine. The
system `openssl` on EL8 and older EL9 cannot do this test. Replace `example.com` with a site on
the server and `ORIGIN_IP` with the server's IP address (do not connect to the hostname: it
resolves to Cloudflare, so you would test Cloudflare instead of your server). For an IPv6 address
use `-connect '[2001:db8::1]:443'`.

```bash
pq_probe() {
  out=$(mktemp) || return 1
  echo | timeout 10 openssl s_client -connect ORIGIN_IP:443 -servername example.com \
    -tls1_3 -groups "$1" > "$out" 2>&1; echo "groups=$1 exit=$?"
  grep -E 'Negotiated TLS1.3 group|Peer Temp Key|alert|connect:' "$out"; rm -f "$out"
}
pq_probe X25519MLKEM768
pq_probe X25519
```

The second run is a classical control.
- `Negotiated TLS1.3 group: X25519MLKEM768` on the first run: the origin supports post-quantum
  key exchange.
- `Peer Temp Key: X25519, 253 bits` on the second run: the server works over TLS 1.3. A classical
  handshake prints this line instead of a `Negotiated TLS1.3 group` line.
- `alert handshake failure` on the first run while the control works: the server refused
  post-quantum key exchange. If the control fails too, the cause is something else (protocols or
  ciphers): check the vhost and the nginx error log.
- `connect:` lines, `exit=124` (timeout), or no group or alert line at all: the test is
  inconclusive. It did not complete a handshake (wrong IP, port, firewall or client). Remove
  `; rm -f "$out"` and the `grep` to see the full output.

Certificate verification messages (for example with a Cloudflare Origin CA certificate) do not
matter here and are left out. If you use Cloudflare Authenticated Origin Pulls
(`ssl_verify_client on`), the group line still counts even if the request is later refused for
the missing client certificate.

To check what a client gets when it sends a classical key share first, use
`-groups X25519:X25519MLKEM768`: a server set up as this guide describes answers
`X25519MLKEM768`. Add `-trace` to see the HelloRetryRequest it uses to ask for the
post-quantum key share.

## Step 2: Remove old 2023 and 2024 settings

Do this before rebuilding nginx in Step 3.

If you followed the 2023 blog post or its 2024 update, look for leftover settings:

```bash
grep -rn -E 'ssl_ecdh_curve|ssl_conf_command' /usr/local/nginx/conf/
grep -n -E 'BORINGSSL_SWITCH|AWS_LC_SWITCH|LIBRESSL_SWITCH|NGINX_QUIC_SUPPORT|OPENSSL_SYSTEM_USE' \
  /usr/local/src/centminmod/inc/custom_config.inc /etc/centminmod/custom_config.inc \
  /usr/local/src/centminmod/inc/z_custom.inc 2>/dev/null
```

Matches under `/usr/local/nginx/conf/acmevhostbackup/` are backup copies that nginx does not
load; you can ignore them. To see only the files nginx loads, including any outside
`/usr/local/nginx/conf`:

```bash
nginx -T | grep -E '^# configuration file|ssl_ecdh_curve|ssl_conf_command'
```

If the config test fails, this prints only nginx's error, which names the file and line. Centmin
Mod reads the three config files in the order listed, so a later one wins (`inc/z_custom.inc`
only exists if you created it). Copy any file you change to a directory outside
`/usr/local/nginx/conf` first, then:

1. Remove every `ssl_ecdh_curve` line that names `X25519Kyber768Draft00`, in `nginx.conf` **and
   in every vhost**. That group no longer exists in current OpenSSL or AWS-LC, and nginx checks
   the line in every HTTPS vhost: `nginx -t` fails with `SSL_CTX_set1_curves_list(...) failed`.
2. Remove `ssl_ecdh_curve X25519MLKEM768:X25519;` lines too. That list leaves out P-256 and P-384,
   so clients that only support those curves cannot connect, and with OpenSSL it keeps clients
   that send an X25519 key share first on X25519.
3. Remove `ssl_conf_command` lines that set `Groups` or `Curves`, or set `ECDHParameters` to a
   list of groups: they override `ssl_ecdh_curve`. If you plan to use AWS-LC, remove every
   `ssl_conf_command` line: nginx built with AWS-LC rejects that directive ("not supported on
   this platform"). A group list you set on purpose for other reasons (for example a compliance
   rule) is yours to keep; Step 3 then does not apply to that server.
4. In `/etc/centminmod/custom_config.inc`, set the library switches you do not want explicitly to
   `'n'` rather than deleting them (Centmin Mod reads `inc/custom_config.inc` first, so a deleted
   line can leave an older `'y'` in effect), and check that `inc/z_custom.inc`, if you have one,
   does not set them back. To go back to the system OpenSSL on EL9 or EL10:

   ```bash
   OPENSSL_SYSTEM_USE='y'
   BORINGSSL_SWITCH='n'
   AWS_LC_SWITCH='n'
   LIBRESSL_SWITCH='n'
   NGINX_QUIC_SUPPORT='n'
   ```

   To switch to AWS-LC instead (EL8, or by choice), set `AWS_LC_SWITCH='y'` with
   `BORINGSSL_SWITCH='n'` and `LIBRESSL_SWITCH='n'`. With both `BORINGSSL_SWITCH='y'` and
   `AWS_LC_SWITCH='y'` set, neither library is built, and `LIBRESSL_SWITCH='y'` overrides AWS-LC.
   BoringSSL is no longer needed, and it has no OCSP stapling in nginx.

The `NGINX_PQ_GROUPS` setting (Step 3, EL9 option A) manages one exact line ending in
`# centminmod-pq-groups`: leave that line as it is. A changed copy of it counts as your own
setting.

Check and apply the config changes:

```bash
nginx -t && ngxreload
```

If you changed a library switch, rebuild nginx in Step 3 (menu option 4) and check the result with
the Step 1 `nginx -V` command. Fix any `nginx -t` error first: Centmin Mod's automatic nginx
updates (`tools/autoupdate.sh`) stop before rebuilding when the current config fails `nginx -t`.

**Where `ssl_ecdh_curve` applies.** nginx takes the key exchange list from the listener's
`default_server` (or the first server on that IP and port), not from the vhost the visitor asked
for. A setting in another vhost on the same listener does not change the key exchange, but
`nginx -t` still checks it. Set it at the `http {}` level, or in the `default_server` vhost, or
not at all.

## Step 3: Turn it on for your OS

### EL10

Nothing to do with the default system OpenSSL on EL10.1+: the default system crypto policy prefers
`X25519MLKEM768`, and nginx's default `ssl_ecdh_curve auto` follows it.

Leave `ssl_ecdh_curve` unset. If you set the system policy to `DEFAULT:NO-PQ` or another policy
on purpose, nginx follows that too.

On EL10, `NGINX_PQ_GROUPS` defaults to `'y'` and only reports. It never changes `nginx.conf`
there. After menu option 4 and a new install, Centmin Mod prints one line, for example:

```
NGINX_PQ_GROUPS: EL10 post-quantum key exchange for HTTPS: on: the system crypto policy DEFAULT offers ML-KEM groups, first X25519MLKEM768
```

When it says `off` or `not checked`, the line gives the reason: an older OpenSSL (EL10.0), a TLS
library without post-quantum support such as quicTLS, a crypto policy without the groups, or an
`ssl_ecdh_curve` or `ssl_conf_command` setting in your nginx config. A line left over from the
EL9 setting (after an EL9 to EL10 upgrade) is removed. Set `NGINX_PQ_GROUPS='n'` in
`/etc/centminmod/custom_config.inc` to turn the report off.

### EL9

EL9.7 and newer ship OpenSSL 3.5, but the default system crypto policy leaves the post-quantum
groups out. If you just updated from an older EL9, restart nginx (`ngxrestart`, not a reload) so
it loads the new OpenSSL library. Then choose one option.

**A. For nginx only, managed by Centmin Mod (recommended).** Tested on AlmaLinux 9.9. Set this
in `/etc/centminmod/custom_config.inc` (it is off by default):

```bash
NGINX_PQ_GROUPS='y'
```

Then update Centmin Mod and rebuild nginx with `centmin` menu option 4 (the same nginx version
is fine):

```bash
cmupdate && centmin
```

Menu option 4 adds one marked line to the `http {}` block of `/usr/local/nginx/conf/nginx.conf`:

```nginx
ssl_ecdh_curve X25519MLKEM768:?SecP256r1MLKEM768:?SecP384r1MLKEM1024/?X25519:?secp256r1:?X448:?secp521r1:?secp384r1:?ffdhe2048:?ffdhe3072:?ffdhe4096:?ffdhe6144:?ffdhe8192; # centminmod-pq-groups
```

The `/` splits the list into two preference groups: the post-quantum hybrids first, then every
classical group the EL9 default policy allows, in the same order. Clients that support a
post-quantum hybrid get one (usually `X25519MLKEM768`), even when they send an X25519 key share
first. Clients that do not support one keep working as before.

It only adds the line when all of these hold, and prints the reason when it skips:
- nginx runs with the system OpenSSL 3.5 or newer;
- the system crypto policy is exactly `DEFAULT`, its group list is the known EL9 default, and FIPS
  mode is off;
- no other `ssl_ecdh_curve` or group-setting `ssl_conf_command` exists in the config nginx loads,
  and `nginx -t` passes;
- `nginx.conf` has the stock `include /usr/local/nginx/conf/ssl_include.conf;` on a line of its
  own, directly in its `http {}` block;
- `NGINX_ALLOWOVERRIDE` is `'y'` (the default);
- the new line passes a test before it is written, and `nginx -t` passes after. If it fails,
  `nginx.conf` is put back from a backup in `/usr/local/nginxbackup/pq-groups/` (the default
  backup directory; menu option 4 prints the path).

If it skips because of a customised `nginx.conf`, use option C. A commented-out copy of the line
counts as "leave it off": menu option 4 does not add it again. A changed copy of the line, or one
moved to another file, is treated as yours: menu option 4 reports it and leaves it alone, so you
need to fix or remove it yourself. If you used option C before, remove that line first.

At the next menu option 4 it removes the line again if you set `NGINX_PQ_GROUPS='n'`, switch nginx
to another library, upgrade to EL10, change the system policy, or an OS update changes the default
group list. It does this even with `NGINX_ALLOWOVERRIDE='n'`, so that `nginx -t` keeps passing. A
removal only sticks once menu option 4 finishes successfully. Rerun menu option 4 after any such
change.

**Before turning on FIPS mode**, set `NGINX_PQ_GROUPS='n'`, run menu option 4, and check with the
`grep` below that the line is gone. FIPS mode needs a reboot, and RHEL's FIPS policy does not
allow `X25519MLKEM768`, so nginx may not start with the line in place.

Check it worked:

```bash
grep -n centminmod-pq-groups /usr/local/nginx/conf/nginx.conf
```

It should print the line exactly as above, not commented out. Then repeat the Step 1 test.

**B. System-wide (not yet tested by Centmin Mod).** Switch the server's crypto policy to the
post-quantum sub-policy. This changes every program on the server that follows the system policy,
not only nginx: PHP, curl, dnf and other TLS clients send larger post-quantum key shares, and the
policy also enables post-quantum signature algorithms. Only for EL9.7 or newer, with nginx on the
system OpenSSL 3.5 (Step 1) and no `ssl_ecdh_curve` or group-setting `ssl_conf_command` left
(Step 2). Do not use it on a server with FIPS, `FUTURE` or a custom policy. The commands only act
on an unmodified `DEFAULT` policy with FIPS off and no local OpenSSL overrides in
`/etc/crypto-policies/local.d` (other files there are normal), and change the policy back if
nginx fails afterwards:

```bash
fips=$(cat /proc/sys/crypto/fips_enabled) || fips=unknown
policy=$(update-crypto-policies --show) || policy=unknown
if [ "$policy" = DEFAULT ] && [ "$fips" = 0 ] && update-crypto-policies --check >/dev/null \
   && locald=$(ls -A /etc/crypto-policies/local.d) && ! printf '%s\n' "$locald" | grep -q '^opensslcnf' \
   && nginx -t; then
  if ! update-crypto-policies --set DEFAULT:PQ; then
    echo "update-crypto-policies --set DEFAULT:PQ failed; check: update-crypto-policies --show"
  elif nginx -t && ngxrestart; then
    echo "Changed the system policy to DEFAULT:PQ"
  else
    echo "nginx failed with DEFAULT:PQ: changing the policy back to DEFAULT"
    if update-crypto-policies --set DEFAULT && nginx -t && ngxrestart; then
      echo "Policy is DEFAULT again and nginx was restarted"
    else
      echo "RECOVERY FAILED: check update-crypto-policies --show and systemctl status nginx"
    fi
  fi
else
  echo "Not changed: policy=$policy fips=$fips, the policy files were edited or have local OpenSSL overrides, or nginx -t failed"
fi
```

Then repeat the Step 1 test. Red Hat recommends a reboot so that every running service picks up a
policy change. Undo it with `update-crypto-policies --set DEFAULT`, then `nginx -t && ngxrestart`
(or reboot).

**C. By hand.** Only when nginx runs with the system OpenSSL 3.5 or newer (Step 1; OpenSSL 3.0 to
3.4 reject the line) and no other `ssl_ecdh_curve` or group-setting `ssl_conf_command` exists
(Step 2). This block checks that the policy is `DEFAULT` with FIPS off and that its group list is
the EL9 default the line repeats, checks `nginx -t`, and makes a backup. Continue only if it
prints `backup made`:

```bash
f=/usr/local/nginx/conf/nginx.conf
el9='*X25519:secp256r1:X448:secp521r1:secp384r1:ffdhe2048:ffdhe3072:ffdhe4096:ffdhe6144:ffdhe8192'
if policy=$(update-crypto-policies --show) && [ "$policy" = DEFAULT ] \
   && fips=$(cat /proc/sys/crypto/fips_enabled) && [ "$fips" = 0 ] \
   && groups=$(grep -E '^[[:space:]]*Groups[[:space:]]*=' /etc/crypto-policies/back-ends/opensslcnf.config) \
   && [ "$(printf '%s\n' "$groups" | sed -E 's/^[[:space:]]*Groups[[:space:]]*=[[:space:]]*//; s/[[:space:]]+$//')" = "$el9" ] \
   && nginx -t && b=$(mktemp /root/nginx.conf.before-pq.XXXXXX) && cp -p "$f" "$b" && cmp -s "$f" "$b"; then
  echo "backup made. To undo later, run: cp -p $b $f && nginx -t && ngxreload"
else
  echo "Stop: the policy is not DEFAULT, FIPS is on, the group list is not the EL9 default, nginx -t failed, or the backup failed"
fi
```

Note the undo command it prints. Then add this line to the `http {}` block of `nginx.conf`, next
to the `include /usr/local/nginx/conf/ssl_include.conf;` line (not inside a `server {}` block, and
not in `ssl_include.conf`, which HTTPS vhosts also include). It has no `# centminmod-pq-groups`
marker, so Centmin Mod leaves it alone:

```nginx
ssl_ecdh_curve X25519MLKEM768:?SecP256r1MLKEM768:?SecP384r1MLKEM1024/?X25519:?secp256r1:?X448:?secp521r1:?secp384r1:?ffdhe2048:?ffdhe3072:?ffdhe4096:?ffdhe6144:?ffdhe8192;
```

Run `nginx -t && ngxreload`, then repeat the Step 1 test: that is the real check, because
`nginx -t` only checks the line once an HTTPS vhost exists, and a reload that nginx rejects keeps
the old settings (look in the nginx error log). If `nginx -t` fails or Step 1 does not show
`X25519MLKEM768`, run the undo command the block printed.

The line applies to every HTTPS site on the server, including sites not behind Cloudflare. Remove
the whole line before you switch nginx to AWS-LC, BoringSSL, LibreSSL or quicTLS, restore an older
nginx binary with `tools/nginx-binary-backup.sh`, change the system policy, or turn on FIPS mode:
AWS-LC rejects it (others are untested), so on a server with HTTPS vhosts menu option 4's
`nginx -t` fails and rolls the upgrade back, and with FIPS on nginx may not start.

### EL8

EL8's system OpenSSL 1.1.1 cannot do post-quantum key exchange. Build nginx with AWS-LC. Add to
`/etc/centminmod/custom_config.inc`:

```bash
AWS_LC_SWITCH='y'
```

(Or, with `PERSISTENT_CONFIG_MENU='y'` set, use `centmin` menu option 7, option 5: it writes the
same setting but does not rebuild.) Then run `centmin` again and rebuild nginx with menu option 4.
Check with the Step 1 `nginx -V` command:

```
built with OpenSSL 1.1.1 (compatible; AWS-LC 5.x) (running with AWS-LC 5.x)
```

AWS-LC supports `X25519MLKEM768` by default; no `ssl_ecdh_curve` line is needed. It also works
on EL9 and EL10 if you prefer it to the system OpenSSL. The standard AWS-LC build is not a
FIPS-validated module: on servers that need FIPS, keep the system OpenSSL.

## Step 4: Cloudflare settings

In the Cloudflare dashboard for your domain, go to **SSL/TLS** → **Overview** →
**Origin connection & post-quantum encryption**:

1. Turn **Automatic key exchange** on. It is on by default, but check: it can be off on older
   zones. Cloudflare scans your origins about once a day, learns that they support
   `X25519MLKEM768`, and then leads with it when it connects. The change rolls out to your traffic
   in stages and can be rolled back by Cloudflare, so there is no fixed deadline; check again after
   a day or two.
2. Leave **Compliance requirements** as they are. If you have none, leave both options unticked.

About **Post-quantum hybrid** under Compliance requirements: it makes Cloudflare offer only
`X25519MLKEM768` on its TLS 1.3 connections to your origins and to every destination your
Workers `fetch()` over TLS 1.3. Anything that cannot do it then fails with a 525 error. Only tick it when every
origin and Worker destination in the zone supports `X25519MLKEM768`. If you already require
**FIPS**, keep it, and check with Cloudflare's documentation that the combination leaves an
allowed key exchange.

**One preference per zone.** Cloudflare picks a single key exchange preference for the whole zone,
weighted by traffic across all of the zone's origins. If one zone (for example `example.com`) has
subdomains on several servers and the busy ones cannot do post-quantum, the zone may stay on
classical key exchange even for your post-quantum-ready server. Upgrade the other origins too, or
put the post-quantum-ready sites in their own zone.

HTTP/3 does not matter here: Cloudflare connects to origins over TCP.

## Step 5: Check what Cloudflare uses

`https://example.com/cdn-cgi/trace` shows `kex=X25519MLKEM768` when your browser reached
Cloudflare with post-quantum key exchange. That is the visitor leg only. To see the Cloudflare to
origin leg, look at the origin.

**Option 1: a temporary check page.** Add this to the HTTPS `server {}` block of the vhost, for
example `/usr/local/nginx/conf/conf.d/example.com.ssl.conf`:

```nginx
  location = /pq-check-temp {
    default_type text/plain;
    add_header Cache-Control "no-store, private" always;
    return 200 "ssl_curve=$ssl_curve\nssl_protocol=$ssl_protocol\npeer=$realip_remote_addr\ncf_ray=$http_cf_ray\n";
  }
```

Run `nginx -t && ngxreload`, then request it through Cloudflare with a unique query string, and
look at the headers too:

```bash
curl -fsS -D - "https://example.com/pq-check-temp?t=$(date +%s)"
```

The result came from your origin when the headers show `cf-cache-status` as `DYNAMIC`, `BYPASS`,
`MISS` or `EXPIRED`, or no `cf-cache-status` at all. `HIT`, `STALE`, `UPDATING` or `REVALIDATED`
means Cloudflare served a stored copy, for example because a cache rule ignores the query string:
exclude this path from caching, or use Option 3.

Illustrative output once Cloudflare uses post-quantum key exchange to your origin:

```
ssl_curve=X25519MLKEM768
ssl_protocol=TLSv1.3
peer=162.158.x.x
cf_ray=8f1a2b3c4d5e6f70-SYD
```

`ssl_curve` is the key exchange of the connection that served the request. Check that `peer` is a
Cloudflare IP: that is the address that actually connected, even with the Cloudflare real IP
include enabled (`cf_ray` is a request header anyone can send). `$realip_remote_addr` needs
nginx's realip module, which Centmin Mod builds by default (`NGINX_REALIP='y'`); if `nginx -t`
reports an unknown variable, use `$remote_addr`. Cloudflare reuses its origin connections, so a
change can take a while to show. With nginx's default header inheritance, the `add_header` line
hides the vhost's other `add_header` headers for this one URL only. Remove the location afterwards
and run `nginx -t && ngxreload`.

**Option 2: the JSON access log.** Centmin Mod's `nginx.conf` defines a `main_json` log format.
Servers installed since October 2023 log `ssl_curve` (the group used), `ssl_curves` (the groups
the client offered) and `ssl_protocol` in it; menu option 4 does not update an existing
`nginx.conf`, so check first. This should print a number above 0:

```bash
grep -c '"ssl_curve":' /usr/local/nginx/conf/nginx.conf
```

If it prints `0`, use Option 1 or Option 3 instead. HTTPS vhosts created by Centmin Mod have a
commented `#access_log ... main_json` line; uncomment it (or add one like it to an older vhost),
run `nginx -t && ngxreload`, and request a page through Cloudflare. JSON log entries are buffered,
so allow a few minutes. Count the groups used for requests that carried a Cloudflare `CF-Ray`
header:

```bash
grep -h '"http_cf_ray": "[^"]' /home/nginx/domains/example.com/log/access.json \
  | grep -o '"ssl_curve": "[^"]*"' | sort | uniq -c
```

No output, or a `No such file` error, means the log has no entries from Cloudflare yet. The counts
are per request: many requests can share one connection. They also include any
direct request that sends its own `CF-Ray` header, and the log cannot tell them apart: `main_json`
records `$remote_addr`, which the Cloudflare real IP include replaces with the visitor's address.
Use Option 1 or Option 3 to see who made the connection. Older nginx versions log a post-quantum
group as a number such as `0x11ec` instead of `X25519MLKEM768`. On OpenSSL, `ssl_curves` on a new
TLS 1.3 connection shows the groups the client offered. If Cloudflare's entries list no `MLKEM`
group, Cloudflare is not offering post-quantum to your origin yet (see Troubleshooting). An empty
`ssl_curves` means unknown: with AWS-LC it is always empty.

**Option 3: Cloudflare Logpush.** Logpush (all plans, with usage-based pricing) has an
`OriginTLSKeyExchangeGroup` field in the HTTP requests dataset: the key exchange of each origin
connection. `UNK` means it could not be determined or no origin connection was made (for example
a cache hit), and `NONE` means RSA key exchange or no TLS.

## Troubleshooting

**Cloudflare still connects with `X25519`.**
- Check that Automatic key exchange is on (Step 4), then allow a day or two for the scan and the
  staged rollout.
- Check the zone's other origins: one preference covers the whole zone.
- Check the SSL/TLS mode is Full, Full (strict) or Strict, and that the origin offers TLS 1.3.
- On OpenSSL, check `ssl_curves` in the JSON log (Step 5, Option 2). If Cloudflare's offer has no
  `MLKEM` group, nothing on the origin can change the result.

**A post-quantum test handshake fails with `alert handshake failure` on EL9.** The system crypto
policy leaves the post-quantum groups out. Do Step 3 for EL9.

**`nginx -t` fails with `SSL_CTX_set1_curves_list(...) failed`.** An `ssl_ecdh_curve` line names a
group the TLS library does not know: usually `X25519Kyber768Draft00` (Step 2, in any vhost), or
the Step 3 EL9 line while nginx uses AWS-LC or an OpenSSL older than 3.5. OpenSSL 3.3 and 3.4
also reject that line, because its first group, `X25519MLKEM768`, is required and they do not
know it.

**`nginx -t` fails with `"ssl_conf_command" directive is not supported on this platform`.**
nginx is built with AWS-LC, which does not support `ssl_conf_command`. Remove those lines.

**`nginx -t` fails with `"ssl_ecdh_curve" directive is duplicate`.** There are two
`ssl_ecdh_curve` lines at the `http {}` level, for example one in `nginx.conf` and one in an
included file. Keep one.

**With AWS-LC, a client that sends an X25519 key share first stays on X25519.** Check that the
vhost has `ssl_prefer_server_ciphers on;`. AWS-LC only moves such clients onto post-quantum when
the server's order applies. Clients that offer only post-quantum groups get one either way.

## FAQ

**Does post-quantum key exchange slow nginx down?** The client's `X25519MLKEM768` key share adds
about 1.2 KB to the TLS ClientHello, and when a HelloRetryRequest is needed the handshake takes one
more round trip. It only affects new connections, and Cloudflare reuses its origin connections.

**Do I need a post-quantum certificate?** No. This guide covers key exchange, which protects
recorded traffic. Certificates (authentication) stay as they are.
